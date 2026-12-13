#include "pch.h"
#include "Config.h"
#include "Main.h"
#include "RaceMenuBridge.h"

#include <RE/RTTI.h>
#include <RE/T/TESObjectACTI.h>
#include "StateLogic.h"

namespace LongLegSeatedFix
{
	namespace
	{
		// 判定"值有没有变"的容差。骨骼值是浮点运算的产物，不能比相等；
		// 0.01 单位约 0.14mm，既远小于任何可见偏移，也远小于 fMinOffset 的默认 0.10。
		constexpr float kEpsilon = 0.01f;

		struct TrackedNode
		{
			std::string		name;
			bool			firstPerson;
			RE::NiAVObject* node{ nullptr };
			float			originalZ{ 0.0f };	 // 站立时的原值。每次坐下重新确认，不跨预设复用
			float			lastTarget{ 0.0f };	 // 我们最后一次写进节点的值，用来判断节点是否还归我们所有
			bool			sampled{ false };
			bool			zeroed{ false };
			bool			missing{ false };		 // 负缓存：本次 3D 生命周期内找不到，就不反复重查
			bool			warnedMissing{ false };	 // 每个 3D 生命周期只告警一次，missing 会被每次坐下清掉
			bool			diagLogged{ false };	 // 诊断模式：每次坐下只打一条 apply 请求，避免 10Hz 刷屏
			bool			conflicted{ false };	 // 本次坐下检测到外部写入，已退出管理，等下次坐下重来
			bool			duplicateOf3P{ false };	 // 第一人称解析到与第三人称同一节点，跳过避免重复处理
		};

		std::vector<TrackedNode> g_nodes{};


		// 3D 根缓存：指针变化即视为 3D 重建，所有节点指针作废
		RE::NiAVObject* g_root3P{ nullptr };
		RE::NiAVObject* g_root1P{ nullptr };
		bool			g_rootsPrimed{ false };	  // 首次拿到非空主 3D 只是"刚出现"，不是重建

		// 以下状态仅在 Update hook（游戏主线程）内读写，无需原子
		bool								  g_wasSitting{ false };
		std::chrono::steady_clock::time_point g_lastCheck{};
		std::chrono::steady_clock::time_point g_lastReapply{};
		int									  g_diagTick{ 0 };
		RE::SIT_SLEEP_STATE		  g_lastSitState{ RE::SIT_SLEEP_STATE::kNormal };

		// 菜单线程投递的"立刻还原"请求：UI 回调不保证在主线程，
		// 由 Poll 在主线程消费，避免与动画/骨骼更新竞争。
		std::atomic_bool g_pendingRestore{ false };
		// 菜单改了设置后请求下一帧立刻重应用，绕过节流
		std::atomic_bool g_pendingReapply{ false };
		// 读档/新游戏后清理 NiOverride 脊柱残留覆盖的请求（存档会持久化这些覆盖）
		std::atomic_bool g_pendingNioPurge{ false };

		RE::NiAVObject* FindNode(RE::PlayerCharacter* a_player, const TrackedNode& a_node)
		{
			RE::NiAVObject* root = a_player->Get3D(a_node.firstPerson);
			if (a_node.firstPerson && !root) {
				// 第一人称 3D 在第三人称视角下通常为空；回退到主 3D 树，
				// 否则第一人称那 5 条规则会永久 missing、完全不生效。
				root = a_player->Get3D(false);
			}
			if (!root) {
				return nullptr;
			}
			return root->GetObjectByName(RE::BSFixedString(a_node.name));
		}

		// 解析节点，带负缓存。仅在 3D 根变化时才会重新尝试。
		RE::NiAVObject* ResolveNode(RE::PlayerCharacter* a_player, TrackedNode& a_node)
		{
			if (a_node.node) {
				return a_node.node;
			}
			if (a_node.missing) {
				return nullptr;
			}
			a_node.node = FindNode(a_player, a_node);
			if (!a_node.node) {
				a_node.missing = true;
				// missing 会被每次坐下的 InvalidatePointers 清掉，用它做去重会变成每次坐下刷一遍；
				// warnedMissing 只在 3D 重建时复位，保证每个生命周期只报一次。
				if (!a_node.warnedMissing) {
					a_node.warnedMissing = true;
					SKSE::log::warn("node not found: {} (fp={}) - skipped; the skeleton must provide the CME nodes",
						a_node.name, a_node.firstPerson);
				}
			}
			return a_node.node;
		}

		// 第一人称若与第三人称解析到同一指针，标记为重复，后续跳过
		void MarkDuplicates()
		{
			for (auto& n : g_nodes) {
				if (!n.firstPerson || !n.node) {
					continue;
				}
				for (const auto& o : g_nodes) {
					if (!o.firstPerson && o.name == n.name && o.node == n.node) {
						n.duplicateOf3P = true;
						break;
					}
				}
			}
		}

		void InvalidatePointers()
		{
			// 只作废指针，保留 sampled / originalZ / zeroed。
			// 这样即便上一次起身恢复失败（节点仍为 0），也不会把 0 采成新原值。
			for (auto& n : g_nodes) {
				n.node = nullptr;
				n.missing = false;
				n.duplicateOf3P = false;
			}
		}

		// 每个 tick 丢弃节点指针缓存，但保留 missing 负缓存、采样状态与重复标记。
		// 用于消除"3D 同址重建 → 地址比较发现不了 → 继续写已释放内存"的盲区。
		// duplicateOf3P 不在这里清：它由 ResampleNodes 计算，第一人称树变化时
		// RefreshRoots 会单独作废对应条目，保留它可以省掉一半重复查找。
		void DropNodePointers()
		{
			for (auto& n : g_nodes) {
				n.node = nullptr;
			}
		}

		void InvalidateRootPointers(bool a_firstPersonOnly)
		{
			// 根或节点身份变化时，旧指针不能再使用；已知的站立原值先保留，
			// 下一轮用节点当前值验证它是否仍属于同一份骨骼预设。
			for (auto& n : g_nodes) {
				if (a_firstPersonOnly && !n.firstPerson) {
					continue;
				}
				n.node = nullptr;
				n.missing = false;
				n.warnedMissing = false;
				n.diagLogged = false;
				n.conflicted = false;
				n.duplicateOf3P = false;
			}
		}

		// 返回 true 表示任一 3D 根变化；坐姿中由调用方验证旧基准，
		// 不在没有站立姿态证据时重新采样。
		bool RefreshRoots(RE::PlayerCharacter* a_player)
		{
			RE::NiAVObject* r3 = a_player->Get3D(false);
			RE::NiAVObject* r1 = a_player->Get3D(true);

			// 首次观测到非空主 3D：这是玩家 3D 刚建好，不是重建。
			// 不单独处理的话每个会话都会打一行 "main 3D root changed"，
			// 排障时会让人误以为换了装备或读了档。
			if (!g_rootsPrimed) {
				if (!r3) {
					return false;	// 还没进游戏，等下一次
				}
				g_rootsPrimed = true;
				g_root3P = r3;
				g_root1P = r1;
				return false;
			}

			const bool mainChanged = (r3 != g_root3P);
			const bool fpChanged = (r1 != g_root1P);
			if (!mainChanged && !fpChanged) {
				return false;
			}
			g_root3P = r3;
			g_root1P = r1;

			if (mainChanged) {
				// 主 3D 整体重建：不能无条件把坐姿中的新值当站立原值。
				// 保留旧基准，随后通过“原值 / 自己写入值 / 第三种值”验证。
				InvalidateRootPointers(false);
				SKSE::log::info("main 3D root changed; validating preserved leg baselines");
				return true;
			}

			// 仅第一人称 3D 变化（视角切换）：保留旧基准供验证，
			// 但绝不能把新树里可能处于坐姿动画中的值直接采成原值。
			InvalidateRootPointers(true);
			SKSE::log::info("first-person 3D root changed; validating preserved leg baselines");
			return true;
		}

		// 在同一个根地址重建时，根指针可能完全不变；节点指针变化是额外证据。
		// 这里每 tick 重新解析并在同一 tick 内使用，不保留跨帧节点指针。
		bool RefreshNodePointers(RE::PlayerCharacter* a_player)
		{
			bool changed = false;
			for (auto& n : g_nodes) {
				auto* previous = n.node;
				n.node = nullptr;
				if (n.missing) {
					continue;
				}

				auto* current = ResolveNode(a_player, n);
				if (previous && current != previous) {
					changed = true;
					n.conflicted = false;
					n.diagLogged = false;
					SKSE::log::info("3D node identity changed: node={} fp={}", n.name, n.firstPerson);
				}
			}
			return changed;
		}

		void ResampleNodes(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::GetSingleton();
			for (auto& n : g_nodes) {
				n.diagLogged = false;	// 每次坐下允许重新打一条诊断日志
				n.conflicted = false;	// 新的一次坐下重新尝试管理
				auto* node = ResolveNode(a_player, n);
				if (!node) {
					n.sampled = false;
					continue;
				}

				const float z = node->local.translate.z;

				// 唯一不能采的情况：上次起身的还原没生效，节点还停在我们写的补偿值上。
				// 采进来会让 originalZ 逐次缩水（22 → 0.99 → 0.04 …），最终彻底失效。
				// 判据只看 zeroed（"我们写过且还没还原"，此时 lastTarget 必定有效），
				// 不要再加 sampled：sampled 会在节点一时解析不到时被清成 false，
				// 而 zeroed 仍是 true、节点也还停在我们的值上——那时会把补偿值当成原值采进来。
				const auto sampleAction = StateLogic::DecideBaselineSample(n.zeroed, z, n.lastTarget, kEpsilon);
				if (sampleAction == StateLogic::BaselineSampleAction::KeepOwnedResidue) {
					// 基准仍然有效（zeroed 意味着我们写过、且还没还原过），只是这次不该覆盖它。
					// 必须把 sampled 立回来：它可能是上一次"节点解析不到"被清成 false 的，
					// 若不恢复，后续 ApplyCompensation / RestoreNodes 会因 !sampled 全部跳过，
					// 节点就永久停在补偿值上，再也还原不回去。
					n.sampled = true;
					if (cfg.diagnosticOnly.load()) {
						SKSE::log::info("resample: node={} fp={} keeps original {:.4f} (node still holds our {:.4f})",
							n.name, n.firstPerson, n.originalZ, z);
					}
					continue;
				}

				// 其余情况一律以节点当前值为准。originalZ 不能跨预设复用：
				// RaceMenu 换预设只改骨骼、不重建 3D 根，这里没有任何事件可监听。
				// 缓存一旦过期，起身时就会把旧预设的值写回新预设（实测腿长被拉成 4 倍）。
				if (n.sampled && std::abs(z - n.originalZ) > kEpsilon) {
					SKSE::log::info("baseline changed: node={} fp={} {:.4f} -> {:.4f}",
						n.name, n.firstPerson, n.originalZ, z);
				}
				n.originalZ = z;
				n.sampled = true;

				if (cfg.diagnosticOnly.load()) {
					SKSE::log::info("resample: node={} fp={} z={:.4f} orig={:.4f}",
						n.name, n.firstPerson, z, n.originalZ);
				}
			}
			MarkDuplicates();
		}

		// ---- 家具分类：后仰是否适用（bSpinePitchSeatsOnly，白名单式） ----
		// 白名单只收两种：酒馆长凳（运行时关键字 BenchTypeAll——由 Sonders
		// Keyword Distribution 在加载期按 EditorID 注入——或模型路径含 "bench"
		// 兜底，workbench 除外）与吧台凳（isBarStool 关键字）。其余一律不接管
		// ——普通椅子、工作台、倚靠、磨刀石、板车、床、跪姿、骑乘，姿势各有归属。
		// 注意：Editor ID 在运行时为空（Skyrim 不加载），所以本插件只能查
		// 关键字与模型路径（NIF 文件名，如 Furniture\FarmTableBench01.nif）。
		// ini 名单（逗号分隔的模型路径子串，不区分大小写）做免重建微调。
		bool g_pitchAllowedThisSit = true;
		bool g_sitFurnitureClassified = false;

		constexpr const char* kPitchDenyKeywords[]{
			// 工作台 / 倚靠（Heels Fix A_Lean / A_Kneel 集合）
			"isEnchanting", "isAlchemy", "isBlacksmithAnvil", "isBlacksmithWorkbench", "isBlacksmithForge",
			"isLeanTable", "isWritingTable", "isGrainMill", "isCraftingOven", "isPullChain", "isSmelter",
			"isTanning", "isKneelingChisel", "isKneeling", "isPickaxeFloor", "isPickaxeTable", "isPickaxeWall",
			"isHammerTable", "isHammerWall", "isStandingChisel", "isWalkThroughWall", "CraftingCookpot",
			"FurnitureCounterLeanMarker", "FurnitureResourceObjectSawmill", "BucketFill", "ActivatorLever",
			"FurnitureWoodChoppingBlock",
			// 坐姿但非直立座椅：磨刀石、板车、盘坐/躺/倚坐等
			"CraftingSmithingSharpeningWheel", "isCartTravelPlayer", "isSitCrossLegged", "isLayDown",
			"isSitLedge", "isGreybeardMeditate", "isIdlePrayCrouched"
		};

		char CharLower(char c)
		{
			return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
		}

		// 不区分大小写的子串查找
		bool ContainsIgnoreCase(std::string_view a_haystack, std::string_view a_needle)
		{
			if (a_needle.empty() || a_haystack.size() < a_needle.size()) {
				return false;
			}
			for (std::size_t pos = 0; pos + a_needle.size() <= a_haystack.size(); ++pos) {
				bool match = true;
				for (std::size_t i = 0; i < a_needle.size(); ++i) {
					if (CharLower(a_haystack[pos + i]) != CharLower(a_needle[i])) {
						match = false;
						break;
					}
				}
				if (match) {
					return true;
				}
			}
			return false;
		}

		// 名单："a, b,c" → 任一条目是模型路径的子串即命中（不区分大小写）
		bool ModelPathInList(std::string_view a_list, std::string_view a_model)
		{
			if (a_list.empty() || a_model.empty()) {
				return false;
			}
			std::size_t pos = 0;
			while (pos <= a_list.size()) {
				const auto comma = a_list.find(',', pos);
				auto entry = a_list.substr(pos, comma == std::string_view::npos ? std::string_view::npos : comma - pos);
				while (!entry.empty() && (entry.front() == ' ' || entry.front() == '\t')) {
					entry.remove_prefix(1);
				}
				while (!entry.empty() && (entry.back() == ' ' || entry.back() == '\t')) {
					entry.remove_suffix(1);
				}
				if (!entry.empty() && ContainsIgnoreCase(a_model, entry)) {
					return true;
				}
				if (comma == std::string_view::npos) {
					break;
				}
				pos = comma + 1;
			}
			return false;
		}

		// 每次坐下分类一次：家具引用建立后锁定结论；建立前保持默认放行、
		// 下一帧再试（坐下动画窗口，最多影响开场一两帧）。
		void UpdateSitFurnitureClassification(RE::PlayerCharacter* a_player, bool a_sitting, const Config& a_cfg)
		{
			if (!a_sitting) {
				g_sitFurnitureClassified = false;
				g_pitchAllowedThisSit = true;
				return;
			}
			if (g_sitFurnitureClassified || !a_cfg.spinePitchSeatsOnly.load()) {
				return;
			}
			// 骑乘：没有家具引用，不属于任何座椅，直接排除
			if (a_player->IsOnMount()) {
				g_sitFurnitureClassified = true;
				g_pitchAllowedThisSit = false;
				SKSE::log::info("riding: spine pitch does not apply");
				return;
			}
			auto furnitureRef = a_player->GetOccupiedFurniture().get();
			if (!furnitureRef) {
				return;	// 家具引用尚未建立，保持默认放行，下一帧再试
			}
			g_sitFurnitureClassified = true;
			auto* acti = skyrim_cast<RE::TESObjectACTI*>(furnitureRef->GetBaseObject());
			const char* modelPtr = (acti && acti->GetModel()) ? acti->GetModel() : "";
			const std::string_view model{ modelPtr };

			const char* why = "not a bench/barstool";
			bool allowed = false;
			if (ModelPathInList(a_cfg.spinePitchAllow, model)) {
				allowed = true;
				why = nullptr;
			} else {
				bool denyKeyword = false;
				if (acti) {
					for (const auto* keyword : kPitchDenyKeywords) {
						if (acti->HasKeywordString(keyword)) {
							why = keyword;
							denyKeyword = true;
							break;
						}
					}
				}
				if (!denyKeyword) {
					const bool isBarStool = acti && acti->HasKeywordString("isBarStool");
					// 长凳双通道：KID（Sonders Keyword Distribution）在加载期按 EditorID
					// 通配符注入的 BenchTypeAll 关键字优先（覆盖 CommonBench/NobleBench 等），
					// 模型名含 bench 兜底（覆盖 KID 未分配到的，如 FarmTableBench01）。
					const bool isBenchByKeyword = acti && acti->HasKeywordString("BenchTypeAll");
					const bool isBenchByModel = ContainsIgnoreCase(model, "bench") && !ContainsIgnoreCase(model, "workbench");
					if (isBarStool || isBenchByKeyword || isBenchByModel) {
						allowed = true;
						why = nullptr;
					}
				}
				if (allowed && ModelPathInList(a_cfg.spinePitchExclude, model)) {
					allowed = false;
					why = "exclude list";
				}
			}
			g_pitchAllowedThisSit = allowed;
			if (allowed) {
				SKSE::log::debug("sit furniture (model={}) allows spine pitch", model);
			} else {
				SKSE::log::info("sit furniture (model={}) gets no spine pitch ({}); add a model-path fragment to sSpinePitchAllow to include it", model, why);
			}
		}

		// 补偿目标与角度数学在 Tuning.h（纯函数，可宿主测试）。
		// 绕 X 轴俯仰。正数在本地坐标系里让上半身向后倒，负数是前倾。
		RE::NiMatrix3 PitchMatrix(float a_degrees)
		{
			const auto  cs = Tuning::PitchCosSinOf(a_degrees);
			const float c = cs.c;
			const float s = cs.s;

			RE::NiMatrix3 m;	// 构造出来是单位阵
			m.entry[1][1] = c;
			m.entry[1][2] = -s;
			m.entry[2][1] = s;
			m.entry[2][2] = c;
			return m;
		}

		// 脊椎后仰独立于腿部补偿流程：它改的是倾角，不参与 g_nodes 的 conflict 状态机。
		// 基准只在站立时采样；如果 3D 在坐姿中重建，新树没有站立基准，就暂停到下次起身，
		// 避免把坐姿动画中的角度当成"原值"长期写回。
		void ApplySpinePitchStandalone(RE::PlayerCharacter* a_player, const Config& a_cfg, bool a_sitting)
		{
			static RE::NiMatrix3   s_original[2]{};
			static bool			   s_sampled[2]{ false };
			static bool			   s_applied[2]{ false };
			static bool			   s_warnedNoBaseline[2]{ false };
			static RE::NiAVObject* s_root[2]{ nullptr, nullptr };
			static RE::NiAVObject* s_node[2]{ nullptr, nullptr };
			static const RE::BSFixedString kName{ "CME Spine [Spn0]" };

			// 第三人称视角下 Get3D(true) 通常为空。若回退到主树，两轮会命中同一个节点，
			// 第二轮会把第一轮的结果当成原始值再乘一次 → 角度翻倍。所以回退时只处理一轮。
			auto* tpRoot = a_player->Get3D(false);
			auto* fpRoot = a_player->Get3D(true);

			for (int i = 0; i < 2; ++i) {
				auto* root = (i == 1) ? (fpRoot ? fpRoot : tpRoot) : tpRoot;
				if (!root) {
					continue;
				}
				if (i == 1 && root == tpRoot) {
					continue;	// 回退到主树：第一轮已经处理过，跳过避免双重旋转
				}

				// 3D 树换了（重建/换装/读档）：旧基准作废。
				if (s_root[i] != root) {
					s_root[i] = root;
					s_node[i] = nullptr;
					s_sampled[i] = false;
					s_applied[i] = false;
					s_warnedNoBaseline[i] = false;
				}

				// 每帧重新解析：同址重建时 root 地址比较发现不了，
				// 缓存的子节点可能已随旧树释放；当前帧解析、当前帧写才安全。
				auto* node = root->GetObjectByName(kName);
				if (s_node[i] != node) {
					// 同一根地址也可能换了一棵新树。节点身份变化后，
					// 旧站立基准不可信：站立时立即重采，坐姿中暂停到下次起身。
					s_node[i] = node;
					s_sampled[i] = false;
					s_applied[i] = false;
					s_warnedNoBaseline[i] = false;
				}
				if (!node) {
					continue;
				}

				if (!a_sitting) {
					// 先还原一次坐姿写入，再把当前站立姿态更新为基准。
					// 站立期间持续采样，坐下时用的就是最后一帧的站立姿态。
					if (s_applied[i]) {
						node->local.rotate = s_original[i];
						s_applied[i] = false;
					}
					s_original[i] = node->local.rotate;
					s_sampled[i] = true;
					s_warnedNoBaseline[i] = false;
					continue;
				}

				if (!s_sampled[i]) {
					if (!s_warnedNoBaseline[i]) {
						s_warnedNoBaseline[i] = true;
						SKSE::log::info("spine pitch skipped: no standing baseline for this 3D tree (fp={})", i == 1);
					}
					continue;
				}

				if (a_cfg.enabled.load() && a_cfg.spinePitch.load() && !a_cfg.diagnosticOnly.load() &&
					std::abs(a_cfg.spinePitchDegrees.load()) >= Tuning::kMinPitchDegrees &&
					(g_pitchAllowedThisSit || !a_cfg.spinePitchSeatsOnly.load())) {
					node->local.rotate = s_original[i] * PitchMatrix(a_cfg.spinePitchDegrees.load());
					s_applied[i] = true;
				} else if (s_applied[i]) {
					// 关掉开关、关掉总开关、或角度归零：立刻还原，不等起身
					node->local.rotate = s_original[i];
					s_applied[i] = false;
				}
			}
		}

		// 抬升同样独立于补偿流程：基准来自站立时的 CME Body / Spine Z。
		// 坐姿中 3D 重建后没有新的站立基准，就暂停到下次起身，避免拿坐姿值当原值。
		void ApplySpineLiftStandalone(RE::PlayerCharacter* a_player, const Config& a_cfg, bool a_sitting)
		{
			static float		  s_bodyOrig[2]{ 0.0f, 0.0f };
			static float		  s_spineOrig[2]{ 0.0f, 0.0f };
			static bool			  s_sampled[2]{ false, false };
			static bool			  s_applied[2]{ false, false };
			static bool			  s_diagLogged[2]{ false, false };
			static bool			  s_warnedNoBaseline[2]{ false, false };
			static RE::NiAVObject* s_root[2]{ nullptr, nullptr };
			static RE::NiAVObject* s_spineNode[2]{ nullptr, nullptr };
			static RE::NiAVObject* s_bodyNode[2]{ nullptr, nullptr };
			static const RE::BSFixedString kSpineName{ "CME Spine [Spn0]" };
			static const RE::BSFixedString kBodyName{ "CME Body [Body]" };

			// 同后仰：回退到主树时只处理一轮，否则抬升量会叠加成两倍
			auto* tpRoot = a_player->Get3D(false);
			auto* fpRoot = a_player->Get3D(true);

			for (int i = 0; i < 2; ++i) {
				auto* root = (i == 1) ? (fpRoot ? fpRoot : tpRoot) : tpRoot;
				if (!root) {
					continue;
				}
				if (i == 1 && root == tpRoot) {
					continue;	// 回退到主树：第一轮已经处理过，跳过避免双重抬升
				}

				// 3D 树换了（重建/换装）：旧基准作废。
				if (s_root[i] != root) {
					s_root[i] = root;
					s_spineNode[i] = nullptr;
					s_bodyNode[i] = nullptr;
					s_sampled[i] = false;
					s_applied[i] = false;
					s_diagLogged[i] = false;
					s_warnedNoBaseline[i] = false;
				}

				// 每帧重新解析，避免同址重建后继续使用旧树的节点指针。
				auto* spine = root->GetObjectByName(kSpineName);
				auto* body = root->GetObjectByName(kBodyName);
				if (s_spineNode[i] != spine || s_bodyNode[i] != body) {
					// 节点换了就说明旧树/旧骨架的站立基准不再适用。
					s_spineNode[i] = spine;
					s_bodyNode[i] = body;
					s_sampled[i] = false;
					s_applied[i] = false;
					s_diagLogged[i] = false;
					s_warnedNoBaseline[i] = false;
				}
				if (!spine) {
					continue;
				}

				if (!a_sitting) {
					if (s_applied[i]) {
						spine->local.translate.z = s_spineOrig[i];
						s_applied[i] = false;
					}
					// 站立期间持续采样：下次坐下用的就是最后一帧站立值。
					s_spineOrig[i] = spine->local.translate.z;
					if (body) {
						s_bodyOrig[i] = body->local.translate.z;
						s_sampled[i] = true;
					} else {
						s_sampled[i] = false;
					}
					s_diagLogged[i] = false;
					s_warnedNoBaseline[i] = false;
					continue;
				}

				if (!s_sampled[i]) {
					if (!s_warnedNoBaseline[i]) {
						s_warnedNoBaseline[i] = true;
						SKSE::log::info("spine lift skipped: no standing baseline for this 3D tree (fp={})", i == 1);
					}
					continue;
				}

				const bool	on = a_cfg.enabled.load() && a_cfg.compensateLowerBody.load() && a_cfg.spineLift.load();
				const float drop = s_bodyOrig[i] * a_cfg.compensation.load();
				const float lift = drop * (static_cast<float>(a_cfg.spineLiftPercent.load()) / 100.0f);
				const bool	shouldApply = on && std::abs(lift) > a_cfg.minOffset.load();

				if (shouldApply && a_cfg.diagnosticOnly.load()) {
					// 诊断模式只打日志，不真的写，也不置 s_applied（没写过就无需还原）
					if (!s_diagLogged[i]) {
						s_diagLogged[i] = true;
						SKSE::log::info("[DIAG] spine lift requested: fp={} {:.4f} -> {:.4f}",
							(i == 1), s_spineOrig[i], s_spineOrig[i] + lift);
					}
				} else if (shouldApply) {
					spine->local.translate.z = s_spineOrig[i] + lift;
					s_applied[i] = true;
				} else if (s_applied[i]) {
					spine->local.translate.z = s_spineOrig[i];
					s_applied[i] = false;
				}
			}
		}

		// ============ NiOverride 通道版脊柱修正（RaceMenu 存在时的首选路径） ============
		// 老路径每帧直写 node->local，绕过了 NiOverride 的合成层；只要 Heels Fix 等
		// 其他 mod 也通过 NiOverride 写 CME Spine，两边就会互相覆盖（NiOverride 应用时
		// 以骨架 NIF 原值乘上自己所有 key 整体重写 local，裸写同样整体替换 local）。
		// 这里的做法是把抬升/后仰写成 NiOverride 覆盖键（key = LongLegSeatedFix）：
		//   - 位置各 key 相加，旋转各 key 相乘 —— 与 Heels Fix 的旋转自动叠加合成；
		//   - NiOverride 自己维护合成结果并随骨架重建重放，不再需要每帧直写；
		//   - 覆盖数据按 formId 存储，与节点指针无关，"重建后暂停"的限制随之消失。
		// 只在状态切换或数值变化时写入，其余帧纯数学比较，开销可忽略。
		struct NioSpineState
		{
			bool	liftApplied{ false };
			bool	pitchApplied{ false };
			bool	diagLogged{ false };
			float	appliedLift{ 0.0f };
			float	appliedPitch{ 0.0f };
		};
		NioSpineState g_nioSpine[2]{};

		constexpr const char* kNioSpineNode = "CME Spine [Spn0]";

		// 骨盆下降基准：CME Body 的站立采样值。g_nodes 在每次坐下时重采（ResampleNodes），
		// 而 CME Body 是静态包装骨（不被动画驱动），坐下时刻的值 == 站立最后一帧的值。
		// 抬升量公式与直写路径一致：bodyOrig * compensation * percent / 100。
		float NioBodyBaseline(int a_index)
		{
			for (const auto& n : g_nodes) {
				if (n.name == "CME Body [Body]" && n.firstPerson == (a_index == 1)) {
					return n.sampled ? n.originalZ : 0.0f;
				}
			}
			return 0.0f;
		}

		void ApplySpineViaNiOverride(RE::PlayerCharacter* a_player, const Config& a_cfg, bool a_sitting)
		{
			const bool enabled = a_cfg.enabled.load();
			const bool diag = a_cfg.diagnosticOnly.load();

			for (int i = 0; i < 2; ++i) {
				const bool fp = (i == 1);
				auto& st = g_nioSpine[i];

				const float bodyOrig = NioBodyBaseline(i);
				const float drop = bodyOrig * a_cfg.compensation.load();
				const float lift = drop * (static_cast<float>(a_cfg.spineLiftPercent.load()) / 100.0f);
				const float pitch = a_cfg.spinePitchDegrees.load();

				// 期望状态不看 diag：诊断模式同样要能算出"本来会写什么"，只打日志不落键。
				const bool requestLift = enabled && a_sitting && a_cfg.compensateLowerBody.load() &&
					a_cfg.spineLift.load() && std::abs(lift) > a_cfg.minOffset.load();
				const bool requestPitch = enabled && a_sitting && a_cfg.spinePitch.load() &&
					std::abs(pitch) >= Tuning::kMinPitchDegrees &&
					(g_pitchAllowedThisSit || !a_cfg.spinePitchSeatsOnly.load());
				const bool wantLift = requestLift && !diag;
				const bool wantPitch = requestPitch && !diag;

				if (wantLift && (!st.liftApplied || std::abs(lift - st.appliedLift) > kEpsilon)) {
					Nio::AddNodePosition(a_player, fp, kNioSpineNode, 0.0f, 0.0f, lift);
					Nio::UpdateNode(a_player, fp, kNioSpineNode);
					if (!st.liftApplied) {
						SKSE::log::info("spine lift via NiOverride (fp={}): z={:.4f}", fp, lift);
					} else {
						// 拖滑块产生的数值微调：只进 debug 日志，避免刷屏
						SKSE::log::debug("spine lift adjusted via NiOverride (fp={}): z={:.4f}", fp, lift);
					}
					st.liftApplied = true;
					st.appliedLift = lift;
				} else if (!wantLift && st.liftApplied) {
					Nio::RemoveNodePosition(a_player, fp, kNioSpineNode);
					Nio::UpdateNode(a_player, fp, kNioSpineNode);
					st.liftApplied = false;
					SKSE::log::info("spine lift removed from NiOverride (fp={})", fp);
				}

				if (wantPitch && (!st.pitchApplied || std::abs(pitch - st.appliedPitch) > kEpsilon)) {
					Nio::AddNodeRotationDeg(a_player, fp, kNioSpineNode, 0.0f, 0.0f, pitch);
					Nio::UpdateNode(a_player, fp, kNioSpineNode);
					if (!st.pitchApplied) {
						SKSE::log::info("spine pitch via NiOverride (fp={}): deg={:.2f}", fp, pitch);
					} else {
						SKSE::log::debug("spine pitch adjusted via NiOverride (fp={}): deg={:.2f}", fp, pitch);
					}
					st.pitchApplied = true;
					st.appliedPitch = pitch;
				} else if (!wantPitch && st.pitchApplied) {
					Nio::RemoveNodeRotation(a_player, fp, kNioSpineNode);
					Nio::UpdateNode(a_player, fp, kNioSpineNode);
					st.pitchApplied = false;
					SKSE::log::info("spine pitch removed from NiOverride (fp={})", fp);
				}

				if (diag && (requestLift || requestPitch) && !st.diagLogged) {
					st.diagLogged = true;
					SKSE::log::info("[DIAG] spine via NiOverride requested: lift={:.4f} pitch={:.2f}deg (fp={})", lift, pitch, fp);
				}
				if (!a_sitting) {
					st.diagLogged = false;
				}
			}
		}

		void ApplyCompensation(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::GetSingleton();
			for (auto& n : g_nodes) {
				if (n.duplicateOf3P || n.conflicted) {
					continue;
				}
				auto* node = ResolveNode(a_player, n);
				if (!node || !n.sampled) {
					continue;
				}

				const float z = node->local.translate.z;

				// 坐姿中出现了既不是原值、也不是我们写入值的第三种值：有人在写这个节点。
				// 这时两个方向都是错的：
				//   采纳它   → 它可能是对方补偿后的值，采成原值等于把腿长永久改小；
				//   继续覆盖 → 起身时会写回一份可能已经过期的原值。
				// 所以本次坐下直接退出管理，让对方完全接管，下次坐下再按站立态重采。
				// 基准只在坐下那一刻确认——那时节点必定是站立态，是唯一可靠的观测点。
				const auto valueKind = StateLogic::ClassifySeatedValue(z, n.originalZ, n.lastTarget, kEpsilon);
				if (valueKind == StateLogic::SeatedValueKind::External) {
					n.conflicted = true;
					SKSE::log::warn("external write while seated: node={} fp={} holds {:.4f}, ours {:.4f}, original {:.4f} - backing off until the next sit",
						n.name, n.firstPerson, z, n.lastTarget, n.originalZ);
					continue;
				}

				if (!cfg.compensateLowerBody.load()) {
					continue;
				}
				// 用原值判定"这个节点是否值得处理"，而不是当前值：
				// 当前值可能已经是我们写入的补偿值，用它会误判成噪声而永久跳过。
				if (std::abs(n.originalZ) <= cfg.minOffset.load()) {
					continue;
				}
				const float target = Tuning::TargetZ(n.originalZ, cfg.compensation.load());

				// 已经到位（含被其他插件改回原值后的重应用）
				if (std::abs(z - target) <= kEpsilon) {
					continue;
				}

				if (cfg.diagnosticOnly.load()) {
					// 诊断模式不写值，z 永远不等于 target，不去重就会每 100ms 刷一行
					if (!n.diagLogged) {
						n.diagLogged = true;
						SKSE::log::info("[DIAG] apply requested: node={} fp={} currentZ={:.4f} originalZ={:.4f} target={:.4f}",
							n.name, n.firstPerson, z, n.originalZ, target);
					}
					continue;
				}

				node->local.translate.z = target;
				n.lastTarget = target;
				// 只在状态首次变化时写日志；被其他插件还原后再次写入不再刷屏
				if (!n.zeroed) {
					SKSE::log::info("apply: node={} fp={} {:.4f} -> {:.4f} (comp {:.0f}%)",
						n.name, n.firstPerson, z, target, cfg.compensation.load() * 100.0f);
				}
				n.zeroed = true;
			}
		}

		void RestoreNodes(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::GetSingleton();
			for (auto& n : g_nodes) {
				if (n.duplicateOf3P) {
					continue;
				}
				auto* node = ResolveNode(a_player, n);
				if (!node || !n.sampled) {
					continue;
				}

				// 本次坐下已经因外部写入退出管理：节点归对方所有，写回去只会覆盖对方的值
				if (n.conflicted) {
					n.zeroed = false;
					continue;
				}

				const float z = node->local.translate.z;

				// 只还原仍然是我们写的那个值。节点若已被别人改写（换预设、其他骨骼插件、
				// RaceMenu 重新应用），说明 originalZ 已经过期——写回去就是拿旧预设覆盖
				// 新预设，实测能把腿长直接拉成 4 倍，且要等下一次 3D 重建才恢复。
				if (!StateLogic::CanRestoreOwnedValue(n.conflicted, z, n.lastTarget, kEpsilon)) {
					SKSE::log::info("restore skipped: node={} fp={} holds {:.4f}, ours was {:.4f} - external change, keep as is",
						n.name, n.firstPerson, z, n.lastTarget);
					n.zeroed = false;	// 下次坐下会按当前值重新定基准
					continue;
				}

				if (cfg.diagnosticOnly.load()) {
					SKSE::log::info("[DIAG] restore requested: node={} fp={} z={:.4f} -> {:.4f}",
						n.name, n.firstPerson, z, n.originalZ);
				}

				// 无论诊断与否都必须真正写回：
				// 若曾经在正常模式下归零、随后切到诊断模式，只打日志会让节点永久停在 0。
				node->local.translate.z = n.originalZ;
				n.lastTarget = n.originalZ;
				n.zeroed = false;
				SKSE::log::info("restore: node={} fp={} {:.4f} -> {:.4f}", n.name, n.firstPerson, z, n.originalZ);
			}
		}

		// 主线程内执行的强制还原：清指针 → 重解析 → 写回采样值 → 清状态。
		void RestoreAllNow(RE::PlayerCharacter* a_player)
		{
			// 指针可能因 3D 重建而失效，先清空缓存再重解析
			InvalidatePointers();
			for (auto& n : g_nodes) {
				n.missing = false;
				auto* node = ResolveNode(a_player, n);
				if (!node) {
					continue;
				}
				if (!n.sampled) {
					// 从未采样过：把当前值当作原值，不做改动
					n.originalZ = node->local.translate.z;
					n.sampled = true;
					continue;
				}

				// 没写过就没有可还原的东西。原实现会在这里无条件写 originalZ，
				// 等于把一份可能过期的缓存盖到当前骨骼上——同样是"拿旧预设覆盖新预设"。
				if (!n.zeroed) {
					continue;
				}

				const float z = node->local.translate.z;
				if (!StateLogic::CanRestoreOwnedValue(false, z, n.lastTarget, kEpsilon)) {
					SKSE::log::info("force restore skipped: node={} fp={} holds {:.4f}, ours was {:.4f}",
						n.name, n.firstPerson, z, n.lastTarget);
					n.zeroed = false;
					continue;
				}

				node->local.translate.z = n.originalZ;
				n.lastTarget = n.originalZ;
				n.zeroed = false;
				SKSE::log::info("force restore: node={} fp={} {:.4f} -> {:.4f}", n.name, n.firstPerson, z, n.originalZ);
			}
			g_wasSitting = false;
		}

		// SIT_SLEEP_STATE 的名字，只在状态转换时打日志，用来观察坐下动画的窗口有多长
		const char* SitStateName(RE::SIT_SLEEP_STATE a_state)
		{
			using S = RE::SIT_SLEEP_STATE;
			switch (a_state) {
			case S::kNormal:			 return "Normal";
			case S::kWantToSit:			 return "WantToSit";
			case S::kWaitingForSitAnim:	 return "WaitingForSitAnim";
			case S::kIsSitting:			 return "IsSitting";
			case S::kWantToStand:		 return "WantToStand";
			case S::kWantToSleep:		 return "WantToSleep";
			case S::kWaitingForSleepAnim: return "WaitingForSleepAnim";
			case S::kIsSleeping:		 return "IsSleeping";
			case S::kWantToWake:		 return "WantToWake";
			default:					 return "Unknown";
			}
		}

		void Poll(RE::PlayerCharacter* a_player)
		{
			const auto& cfg = Config::GetSingleton();
			if (!a_player) {
				return;
			}

			const auto now = std::chrono::steady_clock::now();
			// 菜单刚改过设置：跳过本次节流，让改动立刻反映到骨骼上
			const bool forced = g_pendingReapply.exchange(false);

			// 坐姿判定要在节流之前算：两个独立函数每帧都要用，
			// 否则"改开关后站着不动"或"坐在椅子上调滑块"都不会即时生效。
			bool sittingNow = false;
			if (auto* st = a_player->AsActorState()) {
				using S = RE::SIT_SLEEP_STATE;
				const auto ss = st->GetSitSleepState();
				sittingNow = (ss == S::kWaitingForSitAnim || st->IsSitting()) &&
					(cfg.applyWhileRiding.load() || !a_player->IsOnMount());
			}

			// 读档/新游戏清理：NiOverride 会把覆盖写进存档，进档后先清本插件的脊柱键
			if (g_pendingNioPurge.exchange(false)) {
				Nio::ReleaseSpineKey(a_player);
				for (auto& st : g_nioSpine) {
					st.liftApplied = false;
					st.pitchApplied = false;
					st.diagLogged = false;
				}
			}

			// 后仰家具门控：工作台/倚靠类家具不接管后仰（见 UpdateSitFurnitureClassification）
			UpdateSitFurnitureClassification(a_player, sittingNow, cfg);

			// 后仰与抬升：NiOverride 通道可用时走合成层（只在状态切换时写，
			// 与 Heels Fix 等其他写手自动叠加）；否则退回每帧直写的老路径。
			// 两者都不受节流/坐姿状态机/conflict 影响。
			if (Nio::Available()) {
				ApplySpineViaNiOverride(a_player, cfg, sittingNow);
			} else {
				ApplySpinePitchStandalone(a_player, cfg, sittingNow);
				ApplySpineLiftStandalone(a_player, cfg, sittingNow);
			}

			if (!forced && now - g_lastCheck < std::chrono::milliseconds(cfg.checkIntervalMs.load())) {
				return;
			}
			g_lastCheck = now;
			if (forced) {
				// 同时让下面的周期性重应用立刻触发一次
				g_lastReapply = std::chrono::steady_clock::time_point{};
			}

			// 根变化（3D 重建 / 第一人称切换）会让缓存指针失效。
			// 节点指针再单独比较一次，补上“新树恰好复用旧根地址”的盲区。
			const bool rootChanged = RefreshRoots(a_player);
			bool	   nodeChanged = false;
			if (sittingNow || g_wasSitting) {
				nodeChanged = RefreshNodePointers(a_player);
			} else {
				DropNodePointers();
			}
			const bool treeChanged = rootChanged || nodeChanged;

			// 菜单线程投递的还原请求：在主线程执行
			if (g_pendingRestore.exchange(false)) {
				RestoreAllNow(a_player);
			}

			if (!cfg.enabled.load()) {
				// 停用时把已归零的节点还回去（此时指针刚刷新过，安全）
				if (g_wasSitting) {
					g_wasSitting = false;
					RestoreNodes(a_player);
				}
				return;
			}

			// 状态转换日志：用来观察 kWaitingForSitAnim 窗口有多长，以及补偿在哪个阶段生效。
			// 坐姿判定已在节流前算出（sittingNow），这里复用同一份，避免两处表达式将来改歪。
			auto* state = a_player->AsActorState();
			if (!state) {
				return;
			}
			const auto sitState = state->GetSitSleepState();
			if (sitState != g_lastSitState) {
				SKSE::log::info("sit state: {} -> {}", SitStateName(g_lastSitState), SitStateName(sitState));
				g_lastSitState = sitState;
			}

			// 关键改动：把补偿窗口提前一格到 kWaitingForSitAnim（已到家具旁、坐下动画即将开始）。
			// 原实现只在 IsSitting()（kIsSitting / kWantToStand）为真时补偿，也就是动画播完、
			// 人已经坐定才写值，于是能看到一次明显的下沉。提前一格后，下沉被坐下动画吞掉。
			//
			// 刻意不包含 kWantToSit：那个阶段角色可能还在走向椅子，提前补偿会让走路时腿是短的。
			// kRidingMount 与 kIsSitting 同值，仍然用 IsOnMount() 排除。
			const bool sitting = sittingNow;
			const bool was = g_wasSitting;

			// 刚坐下时在站立姿态上采样。坐姿中若 3D 重建，保留已知站立基准，
			// 用新节点的当前值验证；陌生值直接退出管理，避免把坐姿值当原值。
			if (sitting && !was) {
				g_wasSitting = true;
				SKSE::log::info("=== SIT ENTER (from {}) ===", SitStateName(sitState));
				// 重新解析节点指针，但保留 sampled/originalZ/zeroed：
				// 是否需要重采由 ResampleNodes 自己判断（节点还停在我们写的值上就保留旧原值）。
				InvalidatePointers();
				ResampleNodes(a_player);
				ApplyCompensation(a_player);
				g_lastReapply = now;
				return;
			}

			if (StateLogic::IsMidSitTreeChange(sitting, was, treeChanged)) {
				SKSE::log::info("3D changed while seated; validating preserved leg baselines");
				ApplyCompensation(a_player);
				g_lastReapply = now;
				return;
			}

			if (!sitting && was) {
				g_wasSitting = false;
				SKSE::log::info("=== SIT EXIT ===");
				// 3D 若在起身前已重建，旧指针已作废，无需也无法恢复；新 3D 本就是预设值
				RestoreNodes(a_player);
				return;
			}

			if (sitting && now - g_lastReapply >= std::chrono::milliseconds(cfg.reapplyIntervalMs.load())) {
				// 坐着期间周期性重应用，防止被 MuJointFix 等插件覆盖
				g_lastReapply = now;
				ApplyCompensation(a_player);
			}

			if (cfg.diagnosticOnly.load() && !sitting && (++g_diagTick % 20 == 0)) {
				SKSE::log::info("[DIAG] tick sitting={} nodes={}", sitting, g_nodes.size());
			}
		}

		struct PlayerUpdateHook
		{
			static void thunk(RE::PlayerCharacter* a_self, float a_delta)
			{
				// 先跑原版 Update（动画/骨骼更新），再写入我们的修正，
				// 让归零值成为本帧最终值，而不是被同帧的 Update 覆盖。
				func(a_self, a_delta);
				Poll(a_self);
			}

			static inline REL::Relocation<decltype(thunk)> func{};

			static void Install()
			{
				// PlayerCharacter 的 vtable 前缀与 Actor 布局一致；
				// Actor::Update 位于槽 0x0AD。挂玩家自己的 vtable 才能拦到玩家。
				REL::Relocation<std::uintptr_t> vtbl{ RE::VTABLE_PlayerCharacter[0] };
				func = vtbl.write_vfunc(0x0AD, thunk);
				SKSE::log::info("hooked PlayerCharacter::Update vfunc 0xAD");
			}
		};
	}

	void Install()
	{
		auto& cfg = Config::GetSingleton();
		g_nodes.clear();
		g_nodes.reserve(cfg.rules.size());
		for (const auto& r : cfg.rules) {
			// 具名初始化：字段顺序变动时编译器会报错，而不是静默错位
			g_nodes.push_back(TrackedNode{ .name = r.name, .firstPerson = r.firstPerson });
		}

		// 注意：脊椎（CME Spine）不在这里注册。
		// 它由 ApplySpineViaNiOverride（RaceMenu 存在时）或
		// ApplySpineLiftStandalone / ApplySpinePitchStandalone（回退路径）独立管理，
		// 刻意不放进 g_nodes —— 那套状态机（sampled / conflicted / conflict 检测）
		// 是为腿骨设计的，脊椎一旦被标记 conflicted 就会永久失效（实测过）。

		PlayerUpdateHook::Install();
		SKSE::log::info("LongLegSeatedFix {} installed (diagnostic={}) nodes={}", kVersionString, cfg.diagnosticOnly.load(), g_nodes.size());
	}

	void RequestRestore()
	{
		// 只置位，实际写骨骼由 Poll 在游戏主线程完成。
		// 菜单回调不保证与动画更新同线程，直接写会与骨骼更新竞争。
		g_pendingRestore.store(true);
	}

	void RequestReapply()
	{
		g_pendingReapply.store(true);
	}

	void RequestNioPurge()
	{
		g_pendingNioPurge.store(true);
	}
}
