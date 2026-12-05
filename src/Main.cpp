#include "pch.h"
#include "Config.h"
#include "Main.h"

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

		void ResetAll()
		{
			// 3D 树已整体重建，旧树的一切状态都不再有意义；
			// 新树里的节点本就是预设原值，重新采样是安全的。
			for (auto& n : g_nodes) {
				n.node = nullptr;
				n.sampled = false;
				n.zeroed = false;
				n.missing = false;
				n.warnedMissing = false;	// 新树可能真的带上了 CME 节点，允许重新告警
				n.diagLogged = false;
				n.conflicted = false;
				n.duplicateOf3P = false;
				n.lastTarget = 0.0f;
			}
		}

		// 返回 true 表示主 3D 树发生变化（整体重建），需要重新采样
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
				// 主 3D 整体重建：旧树所有状态作废，新树节点本就是预设原值，重采样安全
				ResetAll();
				SKSE::log::info("main 3D root changed, full reset");
				return true;
			}

			// 仅第一人称 3D 变化（视角切换）：只作废第一人称条目的指针，
			// 保留其 originalZ / zeroed，避免把坐姿中仍为零的节点采成新原值。
			for (auto& n : g_nodes) {
				if (n.firstPerson) {
					n.node = nullptr;
					n.missing = false;
					n.duplicateOf3P = false;
				}
			}
			return false;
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
				const bool ownResidue = n.zeroed && std::abs(z - n.lastTarget) <= kEpsilon;
				if (ownResidue) {
					// 基准仍然有效（zeroed 意味着我们写过、且还没还原过），只是这次不该覆盖它。
					// 必须把 sampled 立回来：它可能是上一次"节点解析不到"被清成 false 的，
					// 若不恢复，后续 ApplyCompensation / RestoreNodes 会因 !sampled 全部跳过，
					// 节点就永久停在补偿值上，再也还原不回去。
					n.sampled = true;
					if (cfg.diagnosticOnly) {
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

				if (cfg.diagnosticOnly) {
					SKSE::log::info("resample: node={} fp={} z={:.4f} orig={:.4f}",
						n.name, n.firstPerson, z, n.originalZ);
				}
			}
			MarkDuplicates();
		}

		// 目标值：按补偿强度保留一部分原始偏移。
		// compensation = 1.0 → 目标 0（完全归零）；0.85 → 保留 15% 偏移，屁股会略高一点点。
		// 写成 constexpr 是为了用下面的 static_assert 把映射的两个端点钉死：
		// 将来谁改坏了公式，编译期就会失败，而不是等玩家发现坐姿不对。
		constexpr float TargetZ(float a_originalZ, float a_compensation)
		{
			return a_originalZ * (1.0f - a_compensation);
		}

		static_assert(TargetZ(5.0f, 1.0f) == 0.0f, "满补偿必须把偏移归零");
		static_assert(TargetZ(-1.5f, 1.0f) == 0.0f, "负偏移在满补偿下同样归零");
		static_assert(TargetZ(5.0f, 0.0f) == 5.0f, "零补偿必须保持原值");
		static_assert(TargetZ(6.5f, kMinCompensation) == 6.5f, "补偿为 0 时必须原样保留");

		// 绕 X 轴俯仰。正数在本地坐标系里让上半身向后倒，负数是前倾。
		RE::NiMatrix3 PitchMatrix(float a_degrees)
		{
			const float rad = a_degrees * 0.017453292519943295f;
			const float c = std::cos(rad);
			const float s = std::sin(rad);

			RE::NiMatrix3 m;	// 构造出来是单位阵
			m.entry[1][1] = c;
			m.entry[1][2] = -s;
			m.entry[2][1] = s;
			m.entry[2][2] = c;
			return m;
		}

		// 脊椎后仰完全独立于补偿流程：
		// 旋转不依赖采样基准，也不该被 conflict 检测踢出——日志证实过，
		// 基准被改成 0 时脊椎会因"z≠originalZ"被误判外部写入，导致后仰永久失效。
		// 这里直接按节点名找节点，只读节点指针，不碰任何 g_nodes 状态。
		void ApplySpinePitchStandalone(RE::PlayerCharacter* a_player, const Config& a_cfg, bool a_sitting)
		{
			static RE::NiMatrix3   s_original[2]{};
			static bool			   s_sampled[2]{ false };
			static bool			   s_applied[2]{ false };
			static RE::NiAVObject* s_root[2]{ nullptr, nullptr };
			static RE::NiAVObject* s_node[2]{ nullptr, nullptr };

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

				// 3D 树换了（重建/换装/读档）：旧矩阵和节点指针一起作废
				if (s_root[i] != root) {
					s_root[i] = root;
					s_node[i] = nullptr;
					s_sampled[i] = false;
					s_applied[i] = false;
				}

				// 节点指针缓存在 root 生命周期内复用：GetObjectByName 是树遍历，
				// 每帧对两棵树各跑一次没必要。root 变了上面就会清空重查。
				if (!s_node[i]) {
					static const RE::BSFixedString kName{ "CME Spine [Spn0]" };
					s_node[i] = root->GetObjectByName(kName);
				}
				auto* node = s_node[i];
				if (!node) {
					continue;
				}

				if (!a_sitting) {
					// 站着不该后仰：若之前坐过还没还原，这里补一次
					if (s_applied[i]) {
						node->local.rotate = s_original[i];
						s_applied[i] = false;
					}
					s_sampled[i] = false;
					continue;
				}

				if (!s_sampled[i]) {
					s_original[i] = node->local.rotate;
					s_sampled[i] = true;
				}

				if (a_cfg.enabled && a_cfg.spinePitch && !a_cfg.diagnosticOnly &&
					std::abs(a_cfg.spinePitchDegrees) >= 0.05f) {
					node->local.rotate = s_original[i] * PitchMatrix(a_cfg.spinePitchDegrees);
					s_applied[i] = true;
				} else if (s_applied[i]) {
					// 关掉开关、关掉总开关、或角度归零：立刻还原，不等起身
					node->local.rotate = s_original[i];
					s_applied[i] = false;
				}
			}
		}

		// 抬升同样独立于补偿流程：
		// 它需要"骨盆下降量"，而这个量来自 CME Body 的站立值。
		// 如果继续读 g_nodes 里的 originalZ，就会被基准污染/conflict 标记连带拖垮
		// （日志实测：conflicted 之后抬升彻底不写）。这里自己采样、自己写。
		void ApplySpineLiftStandalone(RE::PlayerCharacter* a_player, const Config& a_cfg, bool a_sitting)
		{
			static float		  s_bodyOrig[2]{ 0.0f, 0.0f };
			static float		  s_spineOrig[2]{ 0.0f, 0.0f };
			static bool			  s_sampled[2]{ false, false };
			static bool			  s_applied[2]{ false, false };
			static bool			  s_diagLogged[2]{ false, false };
			static RE::NiAVObject* s_root[2]{ nullptr, nullptr };
			static RE::NiAVObject* s_spineNode[2]{ nullptr, nullptr };
			static RE::NiAVObject* s_bodyNode[2]{ nullptr, nullptr };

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

				// 3D 树换了（重建/换装）：旧基准和节点指针一起作废
				if (s_root[i] != root) {
					s_root[i] = root;
					s_spineNode[i] = nullptr;
					s_bodyNode[i] = nullptr;
					s_sampled[i] = false;
					s_applied[i] = false;
					s_diagLogged[i] = false;
				}

				if (!s_spineNode[i]) {
					static const RE::BSFixedString kSpineName{ "CME Spine [Spn0]" };
					s_spineNode[i] = root->GetObjectByName(kSpineName);
				}
				auto* spine = s_spineNode[i];
				if (!spine) {
					continue;
				}

				if (!a_sitting) {
					if (s_applied[i]) {
						spine->local.translate.z = s_spineOrig[i];
						s_applied[i] = false;
					}
					// 起身后作废采样：下次坐下那一刻节点必定是站立态，是唯一可靠的观测点
					s_sampled[i] = false;
					s_diagLogged[i] = false;
					continue;
				}

				if (!s_sampled[i]) {
					if (!s_bodyNode[i]) {
						static const RE::BSFixedString kBodyName{ "CME Body [Body]" };
						s_bodyNode[i] = root->GetObjectByName(kBodyName);
					}
					s_spineOrig[i] = spine->local.translate.z;
					s_bodyOrig[i] = s_bodyNode[i] ? s_bodyNode[i]->local.translate.z : 0.0f;
					s_sampled[i] = true;
				}

				const bool	on = a_cfg.enabled && a_cfg.compensateLowerBody && a_cfg.spineLift;
				const float drop = s_bodyOrig[i] * a_cfg.compensation;
				const float lift = drop * (static_cast<float>(a_cfg.spineLiftPercent) / 100.0f);
				const bool	shouldApply = on && std::abs(lift) > a_cfg.minOffset;

				if (shouldApply && a_cfg.diagnosticOnly) {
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
				if (std::abs(z - n.originalZ) > kEpsilon && std::abs(z - n.lastTarget) > kEpsilon) {
					n.conflicted = true;
					SKSE::log::warn("external write while seated: node={} fp={} holds {:.4f}, ours {:.4f}, original {:.4f} - backing off until the next sit",
						n.name, n.firstPerson, z, n.lastTarget, n.originalZ);
					continue;
				}

				if (!cfg.compensateLowerBody) {
					continue;
				}
				// 用原值判定"这个节点是否值得处理"，而不是当前值：
				// 当前值可能已经是我们写入的补偿值，用它会误判成噪声而永久跳过。
				if (std::abs(n.originalZ) <= cfg.minOffset) {
					continue;
				}
				const float target = TargetZ(n.originalZ, cfg.compensation);

				// 已经到位（含被其他插件改回原值后的重应用）
				if (std::abs(z - target) <= kEpsilon) {
					continue;
				}

				if (cfg.diagnosticOnly) {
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
						n.name, n.firstPerson, z, target, cfg.compensation * 100.0f);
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
				if (std::abs(z - n.lastTarget) > kEpsilon) {
					SKSE::log::info("restore skipped: node={} fp={} holds {:.4f}, ours was {:.4f} - external change, keep as is",
						n.name, n.firstPerson, z, n.lastTarget);
					n.zeroed = false;	// 下次坐下会按当前值重新定基准
					continue;
				}

				if (cfg.diagnosticOnly) {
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
				if (std::abs(z - n.lastTarget) > kEpsilon) {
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
					(cfg.applyWhileRiding || !a_player->IsOnMount());
			}

			// 后仰与抬升：每帧独立处理，不受节流/坐姿状态机/conflict 影响
			ApplySpinePitchStandalone(a_player, cfg, sittingNow);
			ApplySpineLiftStandalone(a_player, cfg, sittingNow);

			if (!forced && now - g_lastCheck < std::chrono::milliseconds(cfg.checkIntervalMs)) {
				return;
			}
			g_lastCheck = now;
			if (forced) {
				// 同时让下面的周期性重应用立刻触发一次
				g_lastReapply = std::chrono::steady_clock::time_point{};
			}

			// 根变化（3D 重建 / 第一人称切换）会让所有缓存指针失效，必须先处理
			const bool rootChanged = RefreshRoots(a_player);

			// 每个 tick 再强制重解析一次节点指针。
			// 仅靠根地址比较有一个盲区：3D 重建后若分配器把新树放在同一基址，
			// rootChanged 为 false，而缓存的子节点可能已指向被释放的内存，
			// 之后每次重应用（10Hz）都会往已释放内存写 z。
			// 重解析成本：坐姿下每 tick 最多 10 次树查找（约 0.1% CPU），站立时不触发。
			DropNodePointers();

			// 菜单线程投递的还原请求：在主线程执行
			if (g_pendingRestore.exchange(false)) {
				RestoreAllNow(a_player);
			}

			if (!cfg.enabled) {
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

			// 刚坐下、或坐着时 3D 被重建：都要重新采样并归零
			if (sitting && (!was || rootChanged)) {
				g_wasSitting = true;
				if (rootChanged) {
					SKSE::log::info("=== SIT ENTER (3D rebuilt, from {}) ===", SitStateName(sitState));
				} else {
					SKSE::log::info("=== SIT ENTER (from {}) ===", SitStateName(sitState));
					// 重新解析节点指针，但保留 sampled/originalZ/zeroed：
					// 是否需要重采由 ResampleNodes 自己判断（节点还停在我们写的值上就保留旧原值）。
					InvalidatePointers();
				}
				ResampleNodes(a_player);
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

			if (sitting && now - g_lastReapply >= std::chrono::milliseconds(cfg.reapplyIntervalMs)) {
				// 坐着期间周期性重应用，防止被 MuJointFix 等插件覆盖
				g_lastReapply = now;
				ApplyCompensation(a_player);
			}

			if (cfg.diagnosticOnly && !sitting && (++g_diagTick % 20 == 0)) {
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
		// 它由 ApplySpineLiftStandalone / ApplySpinePitchStandalone 每帧独立管理，
		// 刻意不放进 g_nodes —— 那套状态机（sampled / conflicted / conflict 检测）
		// 是为腿骨设计的，脊椎一旦被标记 conflicted 就会永久失效（实测过）。

		PlayerUpdateHook::Install();
		SKSE::log::info("LongLegSeatedFix {} installed (diagnostic={}) nodes={}", kVersionString, cfg.diagnosticOnly, g_nodes.size());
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
}
