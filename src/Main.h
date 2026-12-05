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
}
