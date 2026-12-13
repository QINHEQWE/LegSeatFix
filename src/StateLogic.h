#pragma once

// Small, SKSE-free decisions used by the bone state machine.
// Keeping these here lets the host-side tests cover the dangerous cases.
#include <cmath>

namespace LongLegSeatedFix::StateLogic
{
	inline bool NearlyEqual(float a_lhs, float a_rhs, float a_epsilon) noexcept
	{
		return std::abs(a_lhs - a_rhs) <= a_epsilon;
	}

	enum class BaselineSampleAction
	{
		AdoptCurrent,
		KeepOwnedResidue
	};

	// A node still holding the exact value this plugin wrote is not a valid
	// standing baseline. Keep the previous original instead of shrinking it.
	inline BaselineSampleAction DecideBaselineSample(
		bool a_zeroed,
		float a_current,
		float a_lastTarget,
		float a_epsilon) noexcept
	{
		return a_zeroed && NearlyEqual(a_current, a_lastTarget, a_epsilon) ?
		           BaselineSampleAction::KeepOwnedResidue :
		           BaselineSampleAction::AdoptCurrent;
	}

	enum class SeatedValueKind
	{
		Original,
		OwnedTarget,
		External
	};

	// This deliberately recognises only a third value as a conflict. A value
	// equal to the standing original may simply be the engine rewriting the
	// node before our post-Update correction.
	inline SeatedValueKind ClassifySeatedValue(
		float a_current,
		float a_original,
		float a_lastTarget,
		float a_epsilon) noexcept
	{
		if (NearlyEqual(a_current, a_original, a_epsilon)) {
			return SeatedValueKind::Original;
		}
		if (NearlyEqual(a_current, a_lastTarget, a_epsilon)) {
			return SeatedValueKind::OwnedTarget;
		}
		return SeatedValueKind::External;
	}

	inline bool CanRestoreOwnedValue(
		bool a_conflicted,
		float a_current,
		float a_lastTarget,
		float a_epsilon) noexcept
	{
		return !a_conflicted && NearlyEqual(a_current, a_lastTarget, a_epsilon);
	}

	inline bool IsMidSitTreeChange(
		bool a_sitting,
		bool a_wasSitting,
		bool a_treeChanged) noexcept
	{
		return a_sitting && a_wasSitting && a_treeChanged;
	}
}
