#pragma once

#include "pch.h"

namespace LongLegSeatedFix::Nio
{
	// 与 skee64（RaceMenu）的接口交换。skee64 没有导出符号，
	// 唯一的正门是 SKSE 消息 InterfaceExchangeMessage::kMessage_ExchangeInterface：
	// 消费端 Dispatch 一条该消息，skee64 的监听器在同一调用栈里回填 IInterfaceMap。
	// 失败（RaceMenu 未装 / 未初始化 / 接口过旧）时 Available() 保持 false，
	// 上层继续走每帧直写节点的老路径，行为与 1.1.x 完全一致。
	void TryAcquire();

	// NiOverride 通道是否可用。结果在 TryAcquire 成功后固定，之后每帧读取。
	bool Available();

	// 把本插件的 NiOverride 脊柱覆盖键全部移除（双视角、位置+旋转）。
	// 用途：读档/新游戏。NiOverride 会把变换覆盖写进存档，若玩家坐着存档，
	// 站着读档时残留的覆盖会让上半身永久抬升/后仰，必须在进档后主动清除。
	// 只清通道数据，不触碰 Main.cpp 的状态机（由消费方自己重置）。
	void ReleaseSpineKey(RE::PlayerCharacter* a_player);

	// 节点覆盖写接口。key 固定为 "LongLegSeatedFix"，节点由调用方传入。
	// 位置以世界单位叠加（各 key 相加），旋转以角度传入（skee64 接口层
	// 负责度→弧度换算），不同 key 的旋转按序相乘 —— 这正是与 Heels Fix
	// 等其他 NiOverride 写手"叠加而非互踩"的机制。
	bool AddNodePosition(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node, float a_x, float a_y, float a_z);
	bool AddNodeRotationDeg(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node, float a_headingDeg, float a_attitudeDeg, float a_bankDeg);
	bool RemoveNodePosition(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node);
	bool RemoveNodeRotation(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node);
	void UpdateNode(RE::PlayerCharacter* a_player, bool a_firstPerson, const char* a_node);
}
