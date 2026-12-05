#pragma once

// Pure tuning math with no SKSE/CommonLib dependency, so it can be host-tested.
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace LongLegSeatedFix::Tuning
{
	inline constexpr float kMinCompensation = 0.00f;
	inline constexpr float kMaxSpinePitch = 20.0f;
	inline constexpr float kMinPitchDegrees = 0.05f;
	inline constexpr std::int64_t kMinIntervalMs = 16;
	inline constexpr std::int64_t kMaxIntervalMs = 2000;

	inline float DialToCompensation(int a_dial)
	{
		const int clamped = std::clamp(a_dial, 0, 100);
		return kMinCompensation + (1.0f - kMinCompensation) * (static_cast<float>(clamped) / 100.0f);
	}

	inline int CompensationToDial(float a_compensation)
	{
		const float t = (std::clamp(a_compensation, kMinCompensation, 1.0f) - kMinCompensation) / (1.0f - kMinCompensation);
		return static_cast<int>(t * 100.0f + 0.5f);
	}

	inline constexpr float TargetZ(float a_originalZ, float a_compensation)
	{
		return a_originalZ * (1.0f - a_compensation);
	}

	static_assert(TargetZ(5.0f, 1.0f) == 0.0f, "full compensation must zero the offset");
	static_assert(TargetZ(-1.5f, 1.0f) == 0.0f, "negative offsets zero at full compensation");
	static_assert(TargetZ(5.0f, 0.0f) == 5.0f, "zero compensation keeps the original");
	static_assert(TargetZ(6.5f, kMinCompensation) == 6.5f, "kMinCompensation must keep the original");

	inline std::int64_t ClampInterval(unsigned int a_value)
	{
		return std::clamp<std::int64_t>(static_cast<std::int64_t>(a_value), kMinIntervalMs, kMaxIntervalMs);
	}

	struct PitchCosSin
	{
		float c;
		float s;
	};

	inline PitchCosSin PitchCosSinOf(float a_degrees)
	{
		const float rad = a_degrees * 0.017453292519943295f;
		return { std::cos(rad), std::sin(rad) };
	}
}
