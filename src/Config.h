#pragma once

#include "pch.h"
#include "Version.h"	// 由 CMake 生成（build/generated/Version.h），不要手写同名文件
#include "Tuning.h"		// 无 SKSE 依赖的纯数学，便于宿主侧测试

namespace LongLegSeatedFix
{
	// 这些常量/纯函数定义在 Tuning.h；保留别名让现有调用点不变。
	inline constexpr float kMinCompensation = Tuning::kMinCompensation;
	inline constexpr float kMaxSpinePitch = Tuning::kMaxSpinePitch;
	using Tuning::ClampInterval;
	using Tuning::CompensationToDial;
	using Tuning::DialToCompensation;

	// 版本号的唯一来源是 CMakeLists.txt 的 project(... VERSION x.y.z)。
	// CMake 据此生成 Version.h（给代码）和 Version.rc（给 DLL 文件属性），
	// 所以日志、菜单标题、右键属性、SKSE 看到的版本不可能互相不一致。
	inline constexpr int		 kVersionMajor	= LONGLEGSEATEDFIX_VERSION_MAJOR;
	inline constexpr int		 kVersionMinor	= LONGLEGSEATEDFIX_VERSION_MINOR;
	inline constexpr int		 kVersionPatch	= LONGLEGSEATEDFIX_VERSION_PATCH;
	inline constexpr const char* kVersionString = LONGLEGSEATEDFIX_VERSION_STRING;

	struct NodeRule
	{
		std::string name;
		bool        firstPerson;
	};

	class Config
	{
	public:
		static Config& GetSingleton()
		{
			static Config singleton;
			return singleton;
		}

		void Load()
		{
			// 用可执行文件所在目录拼绝对路径，避免依赖进程当前工作目录。
			// 全程 W 版 API：非系统代码页字符、超过 MAX_PATH 的路径都不会被截断或替换。
			wchar_t exeBuf[32768]{};
			const DWORD exeLen = GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
			std::filesystem::path exeDir;
			if (exeLen > 0 && exeLen < std::size(exeBuf)) {
				exeDir = std::filesystem::path(std::wstring(exeBuf, exeLen)).parent_path();
			} else {
				SKSE::log::warn("GetModuleFileNameW failed (len={}, err={}); config path may be wrong", exeLen, GetLastError());
			}

			iniPathW = (exeDir / L"Data" / L"SKSE" / L"Plugins" / L"LongLegSeatedFix.ini").wstring();
			iniPath  = WideToUtf8(iniPathW);

			std::error_code ec;
			if (!std::filesystem::exists(iniPathW, ec)) {
				SKSE::log::warn("config file not found: {} (using built-in defaults)", iniPath);
			}

			const wchar_t* p = iniPathW.c_str();

			enabled		   = GetPrivateProfileIntW(L"General", L"bEnabled", 1, p) != 0;
			// 缺省为正式模式：ini 丢失时插件仍然工作，而不是静默退化成诊断
			diagnosticOnly = GetPrivateProfileIntW(L"General", L"bDiagnosticOnly", 0, p) != 0;

			checkIntervalMs	  = ClampInterval(GetPrivateProfileIntW(L"General", L"uCheckIntervalMs", 150, p));
			reapplyIntervalMs = ClampInterval(GetPrivateProfileIntW(L"General", L"uReapplyIntervalMs", 100, p));

			wchar_t buf[64]{};
			GetPrivateProfileStringW(L"General", L"fMinOffset", L"0.10", buf, static_cast<DWORD>(std::size(buf)), p);
			// 上限防护：误填 100 会让所有节点被跳过、插件静默不工作
			float minOffsetValue = std::clamp(static_cast<float>(std::wcstod(buf, nullptr)), 0.0f, 2.0f);
			if (!std::isfinite(minOffsetValue)) {
				// wcstod 对 "nan" 返回 NaN，clamp 不会拦（比较全为 false）
				minOffsetValue = 0.10f;
			}
			minOffset = minOffsetValue;

			// 补偿强度：0-100，与菜单滑块刻度一致（100 = 完全抵消）
			const int dial = GetPrivateProfileIntW(L"General", L"iCompensation", -1, p);
			if (dial >= 0) {
				compensation = DialToCompensation(dial);
			} else {
				// 兼容旧键 fCompensation（0.70-1.00 小数）；没有就取满补偿
				wchar_t legacy[32]{};
				GetPrivateProfileStringW(L"General", L"fCompensation", L"", legacy, static_cast<DWORD>(std::size(legacy)), p);
				if (legacy[0] != L'\0') {
					const float v = static_cast<float>(std::wcstod(legacy, nullptr));
					compensation = std::isfinite(v) ? std::clamp(v, kMinCompensation, 1.0f) : 1.0f;
				} else {
					compensation = 1.0f;
				}
			}

			// 骑乘时也补偿（默认关闭：骑马不是"浮空"，而是腿长导致脚垂得更低）
			applyWhileRiding = GetPrivateProfileIntW(L"General", L"bApplyWhileRiding", 0, p) != 0;

			// 上下半身分开开关：只想要腿、或只想要上半身的人各取所需。
			compensateLowerBody = GetPrivateProfileIntW(L"General", L"bCompensateLowerBody", 1, p) != 0;

			// 上半身的两种修正各自独立：抬升（改高度，会拉腰）与后仰（改倾角，不拉腰）。
			// 默认只开后仰——实测它能在不拉长腰的前提下解决穿模，抬升留作备用手段。
			spineLift  = GetPrivateProfileIntW(L"General", L"bSpineLift", 0, p) != 0;
			spinePitch = GetPrivateProfileIntW(L"General", L"bSpinePitch", 1, p) != 0;

			// 后仰只作用于"上身可能接触桌面/台面"的座椅：酒馆长椅与吧台凳。
			// 普通椅子、工作台、磨刀石、板车、床、跪姿、骑乘等由自身姿势负责。
			// 1 = 白名单模式（默认）；0 = 旧行为（所有坐姿家具都后仰）。
			// 兼容 1.2.1 的旧键 bSpinePitchChairsOnly（未配置新键时读取它）。
			{
				const int seatsOnly = GetPrivateProfileIntW(L"General", L"bSpinePitchSeatsOnly", -1, p);
				if (seatsOnly >= 0) {
					spinePitchSeatsOnly = seatsOnly != 0;
				} else {
					spinePitchSeatsOnly = GetPrivateProfileIntW(L"General", L"bSpinePitchChairsOnly", 1, p) != 0;
				}
			}

			// 免重建微调名单（逗号分隔的模型路径片段，即 NIF 文件名，不区分大小写）：
			//   sSpinePitchAllow   强制允许（优先于白名单规则）
			//   sSpinePitchExclude 额外强制排除
			{
				wchar_t allowBuf[512]{};
				GetPrivateProfileStringW(L"General", L"sSpinePitchAllow", L"", allowBuf, static_cast<DWORD>(std::size(allowBuf)), p);
				spinePitchAllow = WideToUtf8(allowBuf);
				TrimInPlace(spinePitchAllow);
				wchar_t excludeBuf[512]{};
				GetPrivateProfileStringW(L"General", L"sSpinePitchExclude", L"", excludeBuf, static_cast<DWORD>(std::size(excludeBuf)), p);
				spinePitchExclude = WideToUtf8(excludeBuf);
				TrimInPlace(spinePitchExclude);
			}

			// 骨盆下降量有多少比例改由上半身承担（0 = 完全不抬，100 = 全抬）
			spineLiftPercent = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"General", L"iSpineLiftPercent", 0, p)), 0, 100);

			// 上半身后仰角度：用倾角补回一部分高度差，从而少拉腰
			wchar_t pitchBuf[32]{};
			GetPrivateProfileStringW(L"General", L"fSpinePitchDegrees", L"4.0", pitchBuf, static_cast<DWORD>(std::size(pitchBuf)), p);
			float pitchValue = std::clamp(static_cast<float>(std::wcstod(pitchBuf, nullptr)), -kMaxSpinePitch, kMaxSpinePitch);
			if (!std::isfinite(pitchValue)) {
				pitchValue = 0.0f;
			}
			spinePitchDegrees = pitchValue;

			// 界面语言：auto = 跟随系统语言；其余为强制代码（en/zhs/zht/ja/ko/de/fr/it/es/pl/ru/ptbr/pt/hu/tr/uk/ar）
			wchar_t langBuf[32]{};
			GetPrivateProfileStringW(L"General", L"sLanguage", L"auto", langBuf, static_cast<DWORD>(std::size(langBuf)), p);
			language = WideToUtf8(langBuf);
			TrimInPlace(language);
			if (language.empty()) {
				language = "auto";	  // 键存在但值为空时按自动处理
			}

			// 默认节点清单：RaceMenu 预设里带腿长 Z 平移的 CME 节点
			static constexpr const char* kDefaults[]{
				"CME Body [Body]",
				"CME L Calf [LClf]",
				"CME R Calf [RClf]",
				"CME L Thigh [LThg]",
				"CME R Thigh [RThg]"
			};

			rules.clear();
			rules.reserve(std::size(kDefaults) * 2);
			for (const auto* n : kDefaults) {
				rules.push_back({ n, false });
				rules.push_back({ n, true });
			}

			SKSE::log::info(
				"config: path={} enabled={} diagnosticOnly={} riding={} checkInterval={}ms reapplyInterval={}ms minOffset={:.3f} compensation={:.2f} lower={} lift={}({}%) pitch={}({:.1f}deg) pitchSeatsOnly={} allow=[{}] exclude=[{}] rules={}",
				iniPath, enabled.load(), diagnosticOnly.load(), applyWhileRiding.load(), checkIntervalMs.load(), reapplyIntervalMs.load(),
				minOffset.load(), compensation.load(), compensateLowerBody.load(), spineLift.load(), spineLiftPercent.load(),
				spinePitch.load(), spinePitchDegrees.load(), spinePitchSeatsOnly.load(), spinePitchAllow, spinePitchExclude, rules.size());
		}

		[[nodiscard]] const std::string& GetIniPath() const noexcept { return iniPath; }
		[[nodiscard]] const std::wstring& GetIniPathW() const noexcept { return iniPathW; }

		// 菜单线程与游戏主线程会同时读写这些标量；atomic 避免数据竞争。
		std::atomic<bool>		  enabled{ true };
		std::atomic<bool>		  diagnosticOnly{ false };
		std::atomic<bool>		  applyWhileRiding{ false };
		std::atomic<bool>		  compensateLowerBody{ true };	// 腿骨（CME Body / Calf / Thigh）
		std::atomic<bool>		  spineLift{ false };			// 上半身抬升（会拉长腰）
		std::atomic<bool>		  spinePitch{ true };			// 上半身后仰（不改变骨骼长度）
		std::atomic<bool>		  spinePitchSeatsOnly{ true };	// 后仰仅限普通座椅类家具（白名单模式）
		std::string				  spinePitchAllow{};			// 强制允许后仰的模型路径片段名单（逗号分隔）
		std::string				  spinePitchExclude{};			// 额外强制排除的模型路径片段名单（逗号分隔）
		std::atomic<int>		  spineLiftPercent{ 0 };		// 骨盆下降量里由上半身承担的比例
		std::atomic<float>		  spinePitchDegrees{ 4.0f };	// 正数后仰，负数前倾
		std::atomic<std::int64_t> checkIntervalMs{ 150 };
		std::atomic<std::int64_t> reapplyIntervalMs{ 100 };
		std::atomic<float>		  minOffset{ 0.10f };
		std::atomic<float>		  compensation{ 1.0f };
		std::string				  language{ "auto" };			// 仅 UI 线程读写
		std::vector<NodeRule>	  rules{};

	private:
		Config() = default;

		static std::string WideToUtf8(std::wstring_view a_text)
		{
			if (a_text.empty()) {
				return {};
			}
			const int size = WideCharToMultiByte(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0, nullptr, nullptr);
			if (size <= 0) {
				return {};
			}
			std::string out(static_cast<std::size_t>(size), '\0');
			WideCharToMultiByte(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), out.data(), size, nullptr, nullptr);
			return out;
		}

		// 去掉首尾空白：ini 值是手写或复制的，可能带空格 / 制表符
		static void TrimInPlace(std::string& a_text)
		{
			const auto isSpace = [](unsigned char c) {
				return c == ' ' || c == '\t' || c == '\r' || c == '\n';
			};
			while (!a_text.empty() && isSpace(static_cast<unsigned char>(a_text.front()))) {
				a_text.erase(a_text.begin());
			}
			while (!a_text.empty() && isSpace(static_cast<unsigned char>(a_text.back()))) {
				a_text.pop_back();
			}
		}

		std::string  iniPath{};
		std::wstring iniPathW{};
	};
}
