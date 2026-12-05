#include "Tuning.h"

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

	if (g_failures == 0) {
		std::cout << "All tuning tests passed.\n";
		return 0;
	}

	std::cerr << g_failures << " tuning test(s) failed.\n";
	return 1;
}
