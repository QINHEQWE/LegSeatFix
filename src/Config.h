#pragma once

#include "pch.h"
#include "Version.h"	// 由 CMake 生成（build/generated/Version.h），不要手写同名文件

namespace LongLegSeatedFix
{
	// 补偿强度下限。0 表示滑块可以一路拉到"完全不补偿"，方便对比效果；
	// 需要彻底停用时用 bEnabled，这里不再设下限。
	inline constexpr float kMinCompensation = 0.00f;

	// 上半身后仰的角度上限（度）。20 度已经能让躯干明显远离桌面，
	// 再大就会看出腰部弯折，没有实用价值。
	inline constexpr float kMaxSpinePitch = 20.0f;

	// 版本号的唯一来源是 CMakeLists.txt 的 project(... VERSION x.y.z)。
	// CMake 据此生成 Version.h（给代码）和 Version.rc（给 DLL 文件属性），
	// 所以日志、菜单标题、右键属性、SKSE 看到的版本不可能互相不一致。
	inline constexpr int		 kVersionMajor	= LONGLEGSEATEDFIX_VERSION_MAJOR;
	inline constexpr int		 kVersionMinor	= LONGLEGSEATEDFIX_VERSION_MINOR;
	inline constexpr int		 kVersionPatch	= LONGLEGSEATEDFIX_VERSION_PATCH;
	inline constexpr const char* kVersionString = LONGLEGSEATEDFIX_VERSION_STRING;

	// ini 与滑块统一使用 0-100 的刻度：0 = 只抵消 60%（坐得最高），100 = 完全抵消（坐得最低）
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
			// 用可执行文件所在目录拼绝对路径，避免依赖进程当前工作目录
			char exeBuf[MAX_PATH]{};
			GetModuleFileNameA(nullptr, exeBuf, MAX_PATH);
			const std::filesystem::path exeDir = std::filesystem::path(exeBuf).parent_path();
			iniPath = (exeDir / "Data" / "SKSE" / "Plugins" / "LongLegSeatedFix.ini").string();

			const char* p = iniPath.c_str();

			enabled		   = GetPrivateProfileIntA("General", "bEnabled", 1, p) != 0;
			// 缺省为正式模式：ini 丢失时插件仍然工作，而不是静默退化成诊断
			diagnosticOnly = GetPrivateProfileIntA("General", "bDiagnosticOnly", 0, p) != 0;

			checkIntervalMs	  = ClampInterval(GetPrivateProfileIntA("General", "uCheckIntervalMs", 150, p));
			reapplyIntervalMs = ClampInterval(GetPrivateProfileIntA("General", "uReapplyIntervalMs", 100, p));

			char buf[64]{};
			GetPrivateProfileStringA("General", "fMinOffset", "0.10", buf, sizeof(buf), p);
			// 上限防护：误填 100 会让所有节点被跳过、插件静默不工作
			minOffset = std::clamp(static_cast<float>(std::atof(buf)), 0.0f, 2.0f);
			if (!std::isfinite(minOffset)) {
				// atof 对 "nan" 返回 NaN，clamp 不会拦（比较全为 false）
				minOffset = 0.10f;
			}

			// 补偿强度：0-100，与菜单滑块刻度一致（100 = 完全抵消）
			const int dial = GetPrivateProfileIntA("General", "iCompensation", -1, p);
			if (dial >= 0) {
				compensation = DialToCompensation(dial);
			} else {
				// 兼容旧键 fCompensation（0.70-1.00 小数）；没有就取满补偿
				char legacy[32]{};
				GetPrivateProfileStringA("General", "fCompensation", "", legacy, sizeof(legacy), p);
				if (legacy[0] != '\0') {
					const float v = static_cast<float>(std::atof(legacy));
					compensation = std::isfinite(v) ? std::clamp(v, kMinCompensation, 1.0f) : 1.0f;
				} else {
					compensation = 1.0f;
				}
			}

			// 骑乘时也补偿（默认关闭：骑马不是"浮空"，而是腿长导致脚垂得更低）
			applyWhileRiding = GetPrivateProfileIntA("General", "bApplyWhileRiding", 0, p) != 0;

			// 上下半身分开开关：只想要腿、或只想要上半身的人各取所需。
			compensateLowerBody = GetPrivateProfileIntA("General", "bCompensateLowerBody", 1, p) != 0;

			// 上半身的两种修正各自独立：抬升（改高度，会拉腰）与后仰（改倾角，不拉腰）。
			// 默认只开后仰——实测它能在不拉长腰的前提下解决穿模，抬升留作备用手段。
			spineLift  = GetPrivateProfileIntA("General", "bSpineLift", 0, p) != 0;
			spinePitch = GetPrivateProfileIntA("General", "bSpinePitch", 1, p) != 0;

			// 骨盆下降量有多少比例改由上半身承担（0 = 完全不抬，100 = 全抬）
			spineLiftPercent = std::clamp(static_cast<int>(GetPrivateProfileIntA("General", "iSpineLiftPercent", 0, p)), 0, 100);

			// 上半身后仰角度：用倾角补回一部分高度差，从而少拉腰
			char pitchBuf[32]{};
			GetPrivateProfileStringA("General", "fSpinePitchDegrees", "6.0", pitchBuf, sizeof(pitchBuf), p);
			spinePitchDegrees = std::clamp(static_cast<float>(std::atof(pitchBuf)), -kMaxSpinePitch, kMaxSpinePitch);
			if (!std::isfinite(spinePitchDegrees)) {
				spinePitchDegrees = 0.0f;
			}

			// 界面语言：auto = 跟随系统语言；其余为强制代码（en/zhs/zht/ja/ko/de/fr/it/es/pl/ru/ptbr/pt/hu/tr/uk/ar）
			char langBuf[32]{};
			GetPrivateProfileStringA("General", "sLanguage", "auto", langBuf, sizeof(langBuf), p);
			language = langBuf;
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
				"config: path={} enabled={} diagnosticOnly={} riding={} checkInterval={}ms reapplyInterval={}ms minOffset={:.3f} compensation={:.2f} lower={} lift={}({}%) pitch={}({:.1f}deg) rules={}",
				iniPath, enabled, diagnosticOnly, applyWhileRiding, checkIntervalMs, reapplyIntervalMs, minOffset, compensation,
				compensateLowerBody, spineLift, spineLiftPercent, spinePitch, spinePitchDegrees, rules.size());
		}

		[[nodiscard]] const std::string& GetIniPath() const noexcept { return iniPath; }

		bool				  enabled{ true };
		bool				  diagnosticOnly{ false };
		bool				  applyWhileRiding{ false };
		bool				  compensateLowerBody{ true };	// 腿骨（CME Body / Calf / Thigh）
		bool				  spineLift{ false };			// 上半身抬升（会拉长腰）
		bool				  spinePitch{ true };			// 上半身后仰（不改变骨骼长度）
		int					  spineLiftPercent{ 0 };		// 骨盆下降量里由上半身承担的比例
		float				  spinePitchDegrees{ 6.0f };	// 正数后仰，负数前倾
		std::int64_t		  checkIntervalMs{ 150 };
		std::int64_t		  reapplyIntervalMs{ 100 };
		float				  minOffset{ 0.10f };
		float				  compensation{ 1.0f };
		std::string			  language{ "auto" };
		std::vector<NodeRule> rules{};

	private:
		Config() = default;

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

		// 间隔钳制到 [16ms, 2000ms]，避免 0 导致每帧轮询、或超大值导致永不触发
		static std::int64_t ClampInterval(unsigned int a_value)
		{
			constexpr std::int64_t lo = 16;
			constexpr std::int64_t hi = 2000;
			return std::clamp<std::int64_t>(static_cast<std::int64_t>(a_value), lo, hi);
		}

		std::string iniPath{};
	};
}
