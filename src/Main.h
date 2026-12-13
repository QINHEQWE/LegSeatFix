#pragma once

#include "pch.h"

namespace LongLegSeatedFix
{
	void Install();

	// 投递一次"立即还原"请求：把已补偿的节点写回采样值并清空状态。
	// 只置标志，实际写骨骼在主线程的 Poll 内完成（菜单回调不保证同线程）。
	void RequestRestore();

	// 投递一次"立即重应用"：菜单里改了开关/角度后，不等 150ms 的轮询间隔，
	// 下一帧就把新设置写进骨骼，让调整看起来是实时的。
	void RequestReapply();

	// 投递一次"NiOverride 脊柱键清理"：读档/新游戏时调用。
	// NiOverride 会把变换覆盖写进存档——玩家坐着存档、站着读档时，
	// 残留覆盖会让上半身永久抬升/后仰，必须在进档后主动清掉。
	// 只置标志，实际清理在主线程 Poll 内完成（消息回调不保证同线程）。
	void RequestNioPurge();
}
