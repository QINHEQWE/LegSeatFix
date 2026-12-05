#include "pch.h"
#include "Config.h"
#include "Main.h"
#include "UI.h"
#include "SKEEInterface.h"

extern "C" DLLEXPORT bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);

	auto& cfg = LegSeatFix::Config::GetSingleton();
	cfg.Load();

	SKSE::log::info("LegSeatFix {} loaded (leg-bone Z offset at furniture)", LegSeatFix::kVersionString);

	const auto messaging = SKSE::GetMessagingInterface();
	if (!messaging) {
		SKSE::log::critical("messaging interface unavailable");
		return false;
	}

	if (!messaging->RegisterListener(
		[](SKSE::MessagingInterface::Message* a_msg) {
			// SKEE（RaceMenu）在数据加载后通过自定义消息把接口表递过来。
			// 拿到 NiTransform 才能做脊椎抬升——那是唯一能压过动画/物理的写入方式。
			if (a_msg->type == SKEE::InterfaceExchangeMessage::kMessage_ExchangeInterface) {
				auto* exchange = static_cast<SKEE::InterfaceExchangeMessage*>(a_msg->data);
				if (exchange && exchange->interfaceMap) {
					auto* transform = static_cast<SKEE::INiTransformInterface*>(
						exchange->interfaceMap->QueryInterface("NiTransform"));
					LegSeatFix::SetNiTransformInterface(transform);
				} else {
					SKSE::log::warn("SKEE interface exchange message carried no interface map");
				}
				return;
			}

			if (a_msg->type != SKSE::MessagingInterface::kDataLoaded) {
				return;
			}

			// 只允许安装一次：若本消息被重复投递，第二次 write_vfunc 会把 func
			// 指向我们自己的 thunk，形成 thunk → func → thunk 的无限递归并爆栈。
			static std::atomic_bool s_installed{ false };
			if (s_installed.exchange(true)) {
				SKSE::log::warn("kDataLoaded received again, install skipped");
				return;
			}

			SKSE::log::info("runtime {} / installing hooks", REL::Module::get().version().string("."));
			LegSeatFix::Install();
			LegSeatFix::InstallUI();
		})) {
		SKSE::log::error("failed to register messaging listener - plugin stays loaded but hooks not installed");
		// 不返回 false：插件本体已成功初始化，只是没有 DataLoaded 回调。
		// 返回 false 会让 SKSE 把整个 DLL 判定为加载失败。
	}

	return true;
}

extern "C" DLLEXPORT constinit SKSE::PluginVersionData SKSEPlugin_Version = []() noexcept {
	SKSE::PluginVersionData v;
	v.PluginVersion({ LegSeatFix::kVersionMajor, LegSeatFix::kVersionMinor, LegSeatFix::kVersionPatch });
	v.PluginName("LegSeatFix");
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
