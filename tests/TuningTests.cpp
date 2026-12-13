#include "Tuning.h"
#include "StateLogic.h"

#include <cmath>
#include <iostream>

namespace
{
	int g_failures = 0;

	void Check(bool a_ok, const char* a_what)
	{
		if (!a_ok) {
			std::cerr << "FAIL: " << a_what << '\n';
			++g_failures;
		}
	}

	bool Near(float a_value, float a_expected, float a_eps = 1e-4f)
	{
		return std::abs(a_value - a_expected) <= a_eps;
	}
}

int main()
{
	using namespace LongLegSeatedFix::Tuning;

	Check(Near(DialToCompensation(0), 0.0f), "dial 0");
	Check(Near(DialToCompensation(100), 1.0f), "dial 100");
	Check(Near(DialToCompensation(65), 0.65f), "dial 65");
	Check(Near(DialToCompensation(-10), 0.0f), "dial clamp low");
	Check(Near(DialToCompensation(120), 1.0f), "dial clamp high");

	Check(CompensationToDial(0.0f) == 0, "comp 0");
	Check(CompensationToDial(1.0f) == 100, "comp 1");
	Check(CompensationToDial(0.65f) == 65, "comp 0.65");
	Check(CompensationToDial(-1.0f) == 0, "comp clamp low");
	Check(CompensationToDial(2.0f) == 100, "comp clamp high");
	for (int d = 0; d <= 100; ++d) {
		Check(CompensationToDial(DialToCompensation(d)) == d, "dial round-trip");
	}

	Check(Near(TargetZ(5.0f, 1.0f), 0.0f), "target full");
	Check(Near(TargetZ(5.0f, 0.0f), 5.0f), "target zero");
	Check(Near(TargetZ(6.5f, 0.65f), 2.275f), "target 65%");
	Check(Near(TargetZ(-1.5f, 0.65f), -0.525f), "target negative");

	Check(ClampInterval(0) == 16, "interval low");
	Check(ClampInterval(150) == 150, "interval nominal");
	Check(ClampInterval(5000) == 2000, "interval high");

	const auto zero = PitchCosSinOf(0.0f);
	Check(Near(zero.c, 1.0f) && Near(zero.s, 0.0f), "pitch 0");
	const auto twenty = PitchCosSinOf(20.0f);
	Check(Near(twenty.c, std::cos(20.0f * 0.017453292519943295f)), "pitch cos 20");
	Check(Near(twenty.s, std::sin(20.0f * 0.017453292519943295f)), "pitch sin 20");

	using namespace LongLegSeatedFix::StateLogic;
	constexpr float eps = 0.01f;

	Check(DecideBaselineSample(false, 5.0f, 1.75f, eps) == BaselineSampleAction::AdoptCurrent,
		"normal sample adopts current value");
	Check(DecideBaselineSample(true, 1.75f, 1.75f, eps) == BaselineSampleAction::KeepOwnedResidue,
		"own residue keeps standing baseline");
	Check(DecideBaselineSample(true, 3.0f, 1.75f, eps) == BaselineSampleAction::AdoptCurrent,
		"external change replaces stale residue");
	Check(DecideBaselineSample(false, 0.0f, 0.0f, eps) == BaselineSampleAction::AdoptCurrent,
		"unwritten zero is still sampled");

	Check(ClassifySeatedValue(5.0f, 5.0f, 1.75f, eps) == SeatedValueKind::Original,
		"engine original is recognised");
	Check(ClassifySeatedValue(1.75f, 5.0f, 1.75f, eps) == SeatedValueKind::OwnedTarget,
		"our target is recognised");
	Check(ClassifySeatedValue(3.0f, 5.0f, 1.75f, eps) == SeatedValueKind::External,
		"third value is a conflict");
	Check(ClassifySeatedValue(1.751f, 5.0f, 1.75f, eps) == SeatedValueKind::OwnedTarget,
		"float tolerance applies to owned target");

	Check(CanRestoreOwnedValue(false, 1.75f, 1.75f, eps), "owned value may be restored");
	Check(!CanRestoreOwnedValue(false, 4.0f, 1.75f, eps), "foreign value must not be overwritten");
	Check(!CanRestoreOwnedValue(true, 1.75f, 1.75f, eps), "conflicted node must not be restored");
	Check(IsMidSitTreeChange(true, true, true), "mid-sit rebuild triggers validation");
	Check(!IsMidSitTreeChange(true, false, true), "first sit still samples standing pose");

	if (g_failures == 0) {
		std::cout << "All tuning and state-logic tests passed.\n";
		return 0;
	}

	std::cerr << g_failures << " tuning test(s) failed.\n";
	return 1;
}
