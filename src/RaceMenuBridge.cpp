#include "RaceMenuBridge.h"

#include <RE/S/Sexes.h>
#include <RE/T/TESNPC.h>

namespace LongLegSeatedFix::Nio
{
	namespace
	{
		// ---- skee64 (RaceMenu) 接口 ABI 镜像 ----
		// 这组声明逐字对齐 RaceMenu 源码 IPluginInterface.h 的 INiTransformInterface。
		// vtable 槽位 = 纯虚函数声明顺序，一个都不能增删/换序；
		// 没用到的函数也必须占位，否则后面所有槽位全部错位。
		// 接口无虚析构之外的多重继承，MSVC C++ ABI 稳定，可跨 RaceMenu 版本使用。
		// 版本护栏：GetVersion() < 3 时直接放弃（老版本 vtable 更短，末尾槽位可能不存在）。

		class IPluginInterfaceBase
		{
		public:
			virtual ~IPluginInterfaceBase() = default;
			virtual std::uint32_t GetVersion() = 0;
			virtual void Revert() = 0;
		};

		// 占位类型：仅为保持槽位顺序，参数用引用传不完整类型即可
		class NioNodeVisitor;

		class INiTransformInterface : public IPluginInterfaceBase
		{
		public:
			struct Position
			{
				float x, y, z;
			};
			struct Rotation
			{
				float heading, attitude, bank;	// 度（接口层内部换算成弧度）
			};

			virtual bool HasNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual bool HasNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual bool HasNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual bool HasNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;

			virtual void AddNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Position& position) = 0;
			virtual void AddNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Rotation& rotation) = 0;
			virtual void AddNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, float scale) = 0;
			virtual void AddNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, std::uint32_t scaleMode) = 0;

			virtual Position GetNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual Rotation GetNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual float GetNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual std::uint32_t GetNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;

			virtual bool RemoveNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual bool RemoveNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual bool RemoveNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual bool RemoveNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;

			virtual bool RemoveNodeTransform(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
			virtual void RemoveAllReferenceTransforms(RE::TESObjectREFR* ref) = 0;
			virtual bool GetOverrideNodeTransform(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, std::uint16_t key, RE::NiTransform* result) = 0;
			virtual void UpdateNodeAllTransforms(RE::TESObjectREFR* ref) = 0;
			virtual void VisitNodes(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, NioNodeVisitor& visitor) = 0;
			virtual void UpdateNodeTransforms(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node) = 0;
		};

		class IInterfaceMap
		{
		public:
			// skee64 的 IInterfaceMap 没有虚析构，这里也不能加，否则槽位错位
			virtual IPluginInterfaceBase* QueryInterface(const char* name) = 0;
			virtual bool AddInterface(const char* name, IPluginInterfaceBase* pluginInterface) = 0;
			virtual IPluginInterfaceBase* RemoveInterface(const char* name) = 0;
		};

		struct InterfaceExchangeMessage
		{
			enum : std::uint32_t
			{
				kMessage_ExchangeInterface = 0x9E3779B9
			};

			IInterfaceMap* interfaceMap = nullptr;
		};

		constexpr const char* kKeyName = "LongLegSeatedFix";

		INiTransformInterface* s_transform = nullptr;
		bool  s_exhausted = false;	// 接口确认不可用（缺失或过旧），不再反复尝试
		bool  s_loggedPending = false;

		bool IsFemale(RE::PlayerCharacter* a_player)
		{
			auto* base = a_player ? a_player->GetActorBase() : nullptr;
			return base && base->GetSex() == RE::SEX::kFemale;
		}
	}

	void TryAcquire()
	{
		if (s_transform || s_exhausted) {
			return;
		}
		auto* messaging = SKSE::GetMessagingInterface();
		if (!messaging) {
			return;
		}

		// skee64 的交换监听器在收到这条消息时同步回填 interfaceMap。
		// RaceMenu 尚未走到自己的 kPostLoad 时回填不会发生，等下一次消息再试。
		InterfaceExchangeMessage msg{};
		messaging->Dispatch(InterfaceExchangeMessage::kMessage_ExchangeInterface, &msg, sizeof(msg), nullptr);

		if (!msg.interfaceMap) {
			if (!s_loggedPending) {
				s_loggedPending = true;
				SKSE::log::info("RaceMenu interface exchange pending; will retry when skee64 reports in");
			}
			return;
		}

		auto* tf = static_cast<INiTransformInterface*>(msg.interfaceMap->QueryInterface("NiTransform"));
		if (!tf) {
			SKSE::log::info("RaceMenu responded but exposes no NiTransform interface; spine stays on direct writes");
			s_exhausted = true;
			return;
		}

		const auto version = tf->GetVersion();
		if (version < 3) {
			SKSE::log::warn("RaceMenu NiTransform interface v{} too old for the bridge (need v3); spine stays on direct writes", version);
			s_exhausted = true;
			return;
		}

		s_transform = tf;
		SKSE::log::info("NiOverride bridge ready: INiTransformInterface v{}, spine corrections compose with other NiOverride writers", version);
	}

	bool Available()
	{
		return s_transform != nullptr;
	}

	void ReleaseSpineKey(RE::PlayerCharacter* a_player)
	{
		if (!s_transform || !a_player) {
			return;
		}
		const bool female = IsFemale(a_player);
		bool removedAny = false;
		for (int i = 0; i <= 1; ++i) {
			const bool fp = (i == 1);
			bool removed = s_transform->RemoveNodeTransformPosition(a_player, fp, female, "CME Spine [Spn0]", kKeyName);
			removed |= s_transform->RemoveNodeTransformRotation(a_player, fp, female, "CME Spine [Spn0]", kKeyName);
			if (removed) {
				s_transform->UpdateNodeTransforms(a_player, fp, female, "CME Spine [Spn0]");
				removedAny = true;
			}
		}
		if (removedAny) {
			SKSE::log::info("spine overrides purged from NiOverride (fresh game/save)");
		}
	}

	bool AddNodePosition(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node, float a_x, float a_y, float a_z)
	{
		if (!s_transform || !a_player || !a_node) {
			return false;
		}
		INiTransformInterface::Position pos{ a_x, a_y, a_z };
		s_transform->AddNodeTransformPosition(a_player, a_firstPerson, IsFemale(a_player), a_node, kKeyName, pos);
		return true;
	}

	bool AddNodeRotationDeg(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node, float a_headingDeg, float a_attitudeDeg, float a_bankDeg)
	{
		if (!s_transform || !a_player || !a_node) {
			return false;
		}
		INiTransformInterface::Rotation rot{ a_headingDeg, a_attitudeDeg, a_bankDeg };
		s_transform->AddNodeTransformRotation(a_player, a_firstPerson, IsFemale(a_player), a_node, kKeyName, rot);
		return true;
	}

	bool RemoveNodePosition(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node)
	{
		if (!s_transform || !a_player || !a_node) {
			return false;
		}
		return s_transform->RemoveNodeTransformPosition(a_player, a_firstPerson, IsFemale(a_player), a_node, kKeyName);
	}

	bool RemoveNodeRotation(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node)
	{
		if (!s_transform || !a_player || !a_node) {
			return false;
		}
		return s_transform->RemoveNodeTransformRotation(a_player, a_firstPerson, IsFemale(a_player), a_node, kKeyName);
	}

	void UpdateNode(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node)
	{
		if (!s_transform || !a_player || !a_node) {
			return;
		}
		s_transform->UpdateNodeTransforms(a_player, a_firstPerson, IsFemale(a_player), a_node);
	}
}
