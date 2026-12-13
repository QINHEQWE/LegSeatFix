#include "pch.h"
#include "Config.h"
#include "Main.h"
#include "RaceMenuBridge.h"
#include "UI.h"

extern "C" DLLEXPORT bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);

	auto& cfg = LongLegSeatedFix::Config::GetSingleton();
	cfg.Load();

	// 旧版 DLL 与新版会同时挂钩 PlayerCharacter::Update 并写同一批节点；只提示，不自动删除。
	std::error_code legacyEc;
	const auto legacyDll = std::filesystem::path(cfg.GetIniPathW()).parent_path() / L"LegSeatFix.dll";
	if (std::filesystem::exists(legacyDll, legacyEc)) {
		SKSE::log::warn("legacy LegSeatFix.dll is still present in Data/SKSE/Plugins; remove it so two plugins do not write the same nodes");
	}

	SKSE::log::info("LongLegSeatedFix {} loaded (seated leg-length and posture corrections)", LongLegSeatedFix::kVersionString);

	const auto messaging = SKSE::GetMessagingInterface();
	if (!messaging) {
		SKSE::log::critical("messaging interface unavailable");
		return false;
	}

	// 等 skee64（RaceMenu）就绪后取 INiTransformInterface。
	// 两个入口互为兜底：本插件的 kPostLoad 可能先于 skee64 触发（此时交换无人应答），
	// 收到 skee64 自己的 kPostLoad 时再试一次必然能拿到。
	// 针对 skee64 的监听在下面的 kPostLoad 分支里注册——SKSE 要求注册时对方插件
	// 已登记；在 Load 期注册会失败（CommonLib 会打一条 E 级日志），所以不能放这里。
	if (!messaging->RegisterListener(
		[](SKSE::MessagingInterface::Message* a_msg) {
			// RaceMenu 比我们先完成初始化时，接口交换在这里就能拿到
			if (a_msg->type == SKSE::MessagingInterface::kPostLoad) {
				LongLegSeatedFix::Nio::TryAcquire();

				// skee64 可能在全部 kPostLoad 下发完之后才轮到——挂一个针对它的监听。
				// 此处所有插件已加载完毕，注册必然成功；static 保证只注册一次
				// （每个插件的 kPostLoad 都会进这个分支）。
				static const bool s_skeeListener = []() {
					if (auto* m = SKSE::GetMessagingInterface()) {
						return m->RegisterListener("skee64", [](SKSE::MessagingInterface::Message* a_skeeMsg) {
							if (a_skeeMsg->type == SKSE::MessagingInterface::kPostLoad) {
								LongLegSeatedFix::Nio::TryAcquire();
							}
						});
					}
					return false;
				}();
				(void)s_skeeListener;
			}

			// NiOverride 把变换覆盖写进存档：坐着存档、站着读档会在骨架上留下
			// 本插件的残留覆盖，进档后第一时间清掉。
			// 顺带再试一次接口获取（兜底异常加载顺序）：中途获取是自愈的——
			// NiOverride 应用时以 NIF 原值乘全部 key 整体重写 local，
			// 会顺带抹掉回退路径留下的直写残值；状态机从 false 起步，坐姿中会立即补写。
			if (a_msg->type == SKSE::MessagingInterface::kNewGame ||
				a_msg->type == SKSE::MessagingInterface::kPostLoadGame) {
				LongLegSeatedFix::Nio::TryAcquire();
				LongLegSeatedFix::RequestNioPurge();
			}

			if (a_msg->type != SKSE::MessagingInterface::kDataLoaded) {
				return;
			}

			// 最后一次获取机会（前两步都空说明 RaceMenu 晚装或异常）
			LongLegSeatedFix::Nio::TryAcquire();
			if (!LongLegSeatedFix::Nio::Available()) {
				SKSE::log::info("NiOverride bridge unavailable; spine uses direct node writes (1.1.x behaviour)");
			}

			// 只允许安装一次：若本消息被重复投递，第二次 write_vfunc 会把 func
			// 指向我们自己的 thunk，形成 thunk → func → thunk 的无限递归并爆栈。
			static std::atomic_bool s_installed{ false };
			if (s_installed.exchange(true)) {
				SKSE::log::warn("kDataLoaded received again, install skipped");
				return;
			}

			SKSE::log::info("runtime {} / installing hooks", REL::Module::get().version().string("."));
			LongLegSeatedFix::Install();
			LongLegSeatedFix::InstallUI();
		})) {
		SKSE::log::error("failed to register messaging listener - plugin stays loaded but hooks not installed");
		// 不返回 false：插件本体已成功初始化，只是没有 DataLoaded 回调。
		// 返回 false 会让 SKSE 把整个 DLL 判定为加载失败。
	}

	return true;
}

extern "C" DLLEXPORT constinit SKSE::PluginVersionData SKSEPlugin_Version = []() noexcept {
	SKSE::PluginVersionData v;
	v.PluginVersion({ LongLegSeatedFix::kVersionMajor, LongLegSeatedFix::kVersionMinor, LongLegSeatedFix::kVersionPatch });
	v.PluginName("LongLegSeatedFix");
	v.AuthorName("Jiaye");
	v.UsesNoStructs();
	v.UsesAddressLibrary();
	// 刻意不写 CompatibleVersions：一旦写了，SKSE 就只放行列出的那个运行时
	// （1.6.640 / GOG 版会直接判定不兼容而拒绝加载），Address Library 也就失去意义。
	// 不写时 SKSE 交给 Address Library 判断，1.5.97 / 1.6.x 都能加载。
	// 已实测：1.6.1170。
	v.MinimumRequiredXSEVersion({ 2, 0, 0 });
	return v;
}();
