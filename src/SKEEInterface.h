#pragma once

// SKEE (RaceMenu) 的插件接口，来自 mod 自带的 ModderResource/IPluginInterface.h。
// 只保留 LegSeatFix 用得到的部分，但 **虚函数顺序必须与原始头文件逐字一致**：
// 我们拿到的是别人 vtable 的裸指针，顺序错一位就会调到完全不相干的函数上。
//
// 用途：NiOverride 的节点变换是"叠加"在骨骼更新之后应用的，动画和 HDT-SMP 物理
// 都覆盖不了它。直接写 NiNode::local.translate 会被每帧重算冲掉，所以脊椎这种
// 被动画驱动的节点只能走这条路。

#include <cstdint>

#include <RE/T/TESObjectREFR.h>
#include <RE/N/NiTransform.h>

namespace SKEE
{
	using skee_u32 = std::uint32_t;
	using skee_i32 = std::int32_t;
	using skee_u16 = std::uint16_t;
	using skee_u8 = std::uint8_t;

	class IPluginInterface
	{
	public:
		virtual ~IPluginInterface(){};
		virtual skee_u32 GetVersion() = 0;
		virtual void	 Revert() = 0;
	};

	class IInterfaceMap
	{
	public:
		virtual IPluginInterface* QueryInterface(const char* name) = 0;
		virtual bool			  AddInterface(const char* name, IPluginInterface* pluginInterface) = 0;
		virtual IPluginInterface* RemoveInterface(const char* name) = 0;
	};

	// SKEE 在数据加载后通过 SKSE 消息把这张表递过来
	struct InterfaceExchangeMessage
	{
		enum
		{
			kMessage_ExchangeInterface = 0x9E3779B9
		};

		IInterfaceMap* interfaceMap = nullptr;
	};

	class INiTransformInterface : public IPluginInterface
	{
	public:
		struct Position
		{
			float x, y, z;
		};
		struct Rotation
		{
			float heading, attitude, bank;
		};

		class NodeVisitor
		{
		public:
			virtual bool VisitPosition(const char* node, const char* key, Position& position) = 0;
			virtual bool VisitRotation(const char* node, const char* key, Rotation& rotation) = 0;
			virtual bool VisitScale(const char* node, const char* key, float scale) = 0;
			virtual bool VisitScaleMode(const char* node, const char* key, skee_u32 scaleMode) = 0;
		};

		// 顺序严格照抄 IPluginInterface.h，不得增删或重排
		virtual bool HasNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual bool HasNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual bool HasNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual bool HasNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;

		virtual void AddNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Position& position) = 0;
		virtual void AddNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Rotation& rotation) = 0;
		virtual void AddNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, float scale) = 0;
		virtual void AddNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, skee_u32 scaleMode) = 0;

		virtual Position GetNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual Rotation GetNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual float	 GetNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual skee_u32 GetNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;

		virtual bool RemoveNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual bool RemoveNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual bool RemoveNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual bool RemoveNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;

		virtual bool RemoveNodeTransform(RE::TESObjectREFR* refr, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
		virtual void RemoveAllReferenceTransforms(RE::TESObjectREFR* refr) = 0;

		virtual bool GetOverrideNodeTransform(RE::TESObjectREFR* refr, bool firstPerson, bool isFemale, const char* node, const char* name, skee_u16 key, RE::NiTransform* result) = 0;

		virtual void UpdateNodeAllTransforms(RE::TESObjectREFR* ref) = 0;

		virtual void VisitNodes(RE::TESObjectREFR* refr, bool firstPerson, bool isFemale, NodeVisitor& visitor) = 0;
		virtual void UpdateNodeTransforms(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node) = 0;
	};
}
