#pragma once

#include "pch.h"

namespace LegSeatFix
{
	void Install();

	// 投递一次"立即还原"请求：把已补偿的节点写回采样值并清空状态。
	// 只置标志，实际写骨骼在主线程的 Poll 内完成（菜单回调不保证同线程）。
	void RequestRestore();
}
