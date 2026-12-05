#pragma once

#include "pch.h"

namespace SKEE
{
	class INiTransformInterface;
}

namespace LegSeatFix
{
	void Install();

	// 投递一次"立即还原"请求：把已补偿的节点写回采样值并清空状态。
	// 只置标志，实际写骨骼在主线程的 Poll 内完成（菜单回调不保证同线程）。
	void RequestRestore();

	// SKEE 在数据加载后把接口表递过来；拿到 NiTransform 后才能做脊椎补偿。
	// 拿不到就退回"只补偿腿骨"的行为，不影响主功能。
	void SetNiTransformInterface(SKEE::INiTransformInterface* a_interface);
}
