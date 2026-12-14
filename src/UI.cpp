#include "pch.h"
#include "Config.h"
#include "Main.h"
#include "I18n.h"
#include "UI.h"

// SKSE Menu Framework 从 V2 起不再以独立 imgui.dll 形式分发，
// ImGui 已并入 SKSEMenuFramework.dll。因此这里不链接任何导入库，
// 全部通过 GetProcAddress 动态解析，缺少菜单框架时静默跳过。
namespace LongLegSeatedFix
{
	namespace
	{
		using RenderFn		   = void(__stdcall*)();
		using AddSectionItemFn = void(__cdecl*)(const char*, RenderFn);

		// ImGui 的 C 导出（ig 前缀），实参均为值/指针，调用约定 __cdecl
		using IgCheckboxFn	   = bool(__cdecl*)(const char*, bool*);
		using IgTextFn		   = void(__cdecl*)(const char*, ...);
		using IgTextDisabledFn = void(__cdecl*)(const char*, ...);
		using IgSeparatorFn	   = void(__cdecl*)(float);
		using IgSliderFloatFn  = bool(__cdecl*)(const char*, float*, float, float, const char*, int);
		using IgIsItemDeactivatedAfterEditFn = bool(__cdecl*)();
		// 下拉框：注意必须是 _arr 版本。
		// igCombo_Str 收的是"\0 分隔的单个字符串"，传指针数组会被当成字符数据读出乱码；
		// igCombo_Str_arr 才是 (label, int*, const char* const items[], count, popup_height)。
		using IgComboStrFn	   = bool(__cdecl*)(const char*, int*, const char* const*, int, int);
		using IgPushItemWidthFn = void(__cdecl*)(float);
		using IgPopItemWidthFn	= void(__cdecl*)();
		// 只取字号（float 返回值，ABI 简单）。不用 igCalcTextSize：
		// 它的导出是带隐藏返回缓冲区的包装，按 ImVec2 返回值调用会拿到垃圾宽度。
		using IgGetFontSizeFn	= float(__cdecl*)();
		using IgGetFrameHeightFn = float(__cdecl*)();
		// 当前字体对象（ImFont*）。只在 Render 回调内有效。
		using IgGetFontFn = void*(__cdecl*)();
		// ImWchar 为 16 位；返回 nullptr 表示该字体确实没有这个字形
		// 单字符前进宽度（像素）；缺字返回负数
		using FontCharAdvanceFn = float(__cdecl*)(const void*, unsigned short);

		struct Api
		{
			IgCheckboxFn	  Checkbox{ nullptr };
			IgTextFn		  Text{ nullptr };
			IgTextDisabledFn  TextDisabled{ nullptr };
			IgSeparatorFn	  Separator{ nullptr };
			IgSliderFloatFn	  SliderFloat{ nullptr };
			IgIsItemDeactivatedAfterEditFn IsItemDeactivatedAfterEdit{ nullptr };
			IgComboStrFn	  ComboStr{ nullptr };
			IgPushItemWidthFn PushItemWidth{ nullptr };
			IgPopItemWidthFn  PopItemWidth{ nullptr };
			IgGetFontSizeFn	  GetFontSize{ nullptr };
			IgGetFrameHeightFn FrameHeight{ nullptr };
			IgGetFontFn		  GetFont{ nullptr };
			FontCharAdvanceFn CharAdvance{ nullptr };
		};

		Api				 g_api{};
		AddSectionItemFn g_addSectionItem{ nullptr };
		void*			 g_font{ nullptr };	  // 本帧字体，Render 开头刷新

		// 补偿下限常量定义在 Config.h（kMinCompensation），菜单与 ini 共用

		std::wstring Utf8ToWide(const std::string& a_text)
		{
			if (a_text.empty()) {
				return {};
			}
			const int size = MultiByteToWideChar(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), nullptr, 0);
			if (size <= 0) {
				return {};
			}
			std::wstring out(static_cast<std::size_t>(size), L'\0');
			MultiByteToWideChar(CP_UTF8, 0, a_text.data(), static_cast<int>(a_text.size()), out.data(), size);
			return out;
		}

		void SaveConfig()
		{
			const auto& cfg = Config::GetSingleton();
			const wchar_t* p = cfg.GetIniPathW().c_str();

			const auto writeBool = [p](const wchar_t* a_key, bool a_value) {
				WritePrivateProfileStringW(L"General", a_key, a_value ? L"1" : L"0", p);
			};

			writeBool(L"bEnabled", cfg.enabled.load());
			writeBool(L"bApplyWhileRiding", cfg.applyWhileRiding.load());

			const std::wstring lang = Utf8ToWide(cfg.language);
			WritePrivateProfileStringW(L"General", L"sLanguage", lang.c_str(), p);

			wchar_t buf[32]{};
			std::swprintf(buf, std::size(buf), L"%d", CompensationToDial(cfg.compensation.load()));
			WritePrivateProfileStringW(L"General", L"iCompensation", buf, p);

			writeBool(L"bCompensateLowerBody", cfg.compensateLowerBody.load());
			writeBool(L"bSpineLift", cfg.spineLift.load());
			writeBool(L"bSpinePitch", cfg.spinePitch.load());

			std::swprintf(buf, std::size(buf), L"%d", cfg.spineLiftPercent.load());
			WritePrivateProfileStringW(L"General", L"iSpineLiftPercent", buf, p);

			std::swprintf(buf, std::size(buf), L"%.1f", cfg.spinePitchDegrees.load());
			WritePrivateProfileStringW(L"General", L"fSpinePitchDegrees", buf, p);
		}

		// 拖动滑块时 ImGui 每帧都返回 true，直接写 ini 会变成每秒几十次文件写入。
		// 这里改成"标脏 + 空闲 200ms 后落盘"：拖动过程中内存里的 cfg 已经是新值
		// （骨骼立刻响应），只有持久化被合并了。
		bool								  g_iniDirty{ false };
		std::chrono::steady_clock::time_point g_iniDirtyAt{};

		void MarkIniDirty()
		{
			g_iniDirty = true;
			g_iniDirtyAt = std::chrono::steady_clock::now();
		}

		void FlushIniIfIdle()
		{
			if (!g_iniDirty) {
				return;
			}
			if (std::chrono::steady_clock::now() - g_iniDirtyAt < std::chrono::milliseconds(200)) {
				return;
			}
			SaveConfig();
			g_iniDirty = false;
		}

		// 必须紧跟滑块调用：ImGui 的 IsItemDeactivatedAfterEdit 只对"最后提交的控件"有意义。
		// 这样松开鼠标就立刻落盘，不依赖菜单继续 Render 到 200ms 空闲窗口。
		void FlushAfterSliderEdit()
		{
			if (g_iniDirty && g_api.IsItemDeactivatedAfterEdit && g_api.IsItemDeactivatedAfterEdit()) {
				SaveConfig();
				g_iniDirty = false;
			}
		}

		// 统一用 "%s" 转发，避免译文里出现 % 时被当成格式符
		void Txt(const char* a_text)
		{
			if (g_api.Text) {
				g_api.Text("%s", a_text);
			}
		}

		void TxtDim(const char* a_text)
		{
			if (g_api.TextDisabled) {
				g_api.TextDisabled("%s", a_text);
			}
		}

		void Sep()
		{
			if (g_api.Separator) {
				g_api.Separator(0.0f);
			}
		}

		// 切换界面语言：写入 sLanguage 并立即生效（菜单下一帧即换语言）
		void ApplyLanguage(int a_index)
		{
			if (a_index < 0 || a_index >= I18n::kLanguageCount) {
				return;
			}
			auto& cfg = Config::GetSingleton();
			cfg.language = I18n::kLanguageCodes[a_index];
			I18n::Init(cfg.language);
			SaveConfig();
		}

		float CurrentFontSize()
		{
			float fontSize = 0.0f;
			if (g_api.GetFontSize) {
				fontSize = g_api.GetFontSize();
			}
			if (!(fontSize > 1.0f)) {	  // 也挡住 NaN / 0
				fontSize = 13.0f;		  // 框架未导出字号时的 ImGui 默认值
			}
			return fontSize;
		}

		// 解码一个 UTF-8 码点，返回下一个字节位置
		const unsigned char* Utf8Decode(const unsigned char* a_p, unsigned int& a_cp)
		{
			const unsigned char c = *a_p;
			if (c < 0x80) {
				a_cp = c;
				return a_p + 1;
			}

			int			 extra = 0;
			unsigned int cp = 0;
			if ((c & 0xE0) == 0xC0) {
				cp = c & 0x1F;
				extra = 1;
			} else if ((c & 0xF0) == 0xE0) {
				cp = c & 0x0F;
				extra = 2;
			} else if ((c & 0xF8) == 0xF0) {
				cp = c & 0x07;
				extra = 3;
			} else {
				a_cp = 0xFFFD;
				return a_p + 1;
			}

			for (int i = 1; i <= extra; ++i) {
				if ((a_p[i] & 0xC0) != 0x80) {
					a_cp = 0xFFFD;
					return a_p + i;
				}
				cp = (cp << 6) | (a_p[i] & 0x3F);
			}
			a_cp = cp;
			return a_p + 1 + extra;
		}

		// 该码点是否占双倍字宽（CJK / 假名 / 韩文 / 全角）
		bool IsWideCodepoint(unsigned int a_cp)
		{
			return (a_cp >= 0x1100 && a_cp <= 0x115F) ||
				   (a_cp >= 0x2E80 && a_cp <= 0xA4CF) ||
				   (a_cp >= 0xAC00 && a_cp <= 0xD7A3) ||
				   (a_cp >= 0xF900 && a_cp <= 0xFAFF) ||
				   (a_cp >= 0xFF00 && a_cp <= 0xFF60);
		}

		// 文本像素宽度：优先取字体真实前进宽度，取不到时按字号估算
		float TextWidthPx(const char* a_text, float a_fontSize)
		{
			float		width = 0.0f;
			const auto* p = reinterpret_cast<const unsigned char*>(a_text);
			while (p && *p) {
				unsigned int cp = 0;
				p = Utf8Decode(p, cp);

				float advance = -1.0f;
				if (g_font && g_api.CharAdvance && cp <= 0xFFFF) {
					advance = g_api.CharAdvance(g_font, static_cast<unsigned short>(cp));
				}
				if (!(advance > 0.0f)) {	  // 缺字或拿不到度量
					advance = IsWideCodepoint(cp) ? a_fontSize : a_fontSize * 0.55f;
				}
				width += advance;
			}
			return width;
		}

		// 语言下拉框宽度：按实际最长的一项定宽，不占满整行。
		float LanguageComboWidth()
		{
			const float		   fontSize = CurrentFontSize();
			const char* const* names = I18n::NativeNames();

			float maxText = 0.0f;
			for (int i = 0; i < I18n::kLanguageCount; ++i) {
				maxText = std::max(maxText, TextWidthPx(names[i], fontSize));
			}

			// 右侧下拉箭头约占一个行高，再留一点内边距
			float chrome = g_api.FrameHeight ? g_api.FrameHeight() : 0.0f;
			if (!(chrome > 0.0f)) {
				chrome = fontSize * 1.4f;
			}
			return std::clamp(maxText + chrome + fontSize * 0.5f, 110.0f, 360.0f);
		}

		// 把译文里的 {n} 替换成百分比数字。刻意不走 printf：
		// 译文是纯数据，一旦有人写出未转义的 %s，snprintf 会去栈上取参数直接崩。
		void ExpandPercentToken(const char* a_fmt, int a_percent, char* a_out, std::size_t a_outSize)
		{
			if (!a_out || a_outSize == 0) {
				return;
			}
			char num[8]{};
			std::snprintf(num, sizeof(num), "%d", a_percent);	// 这里只有数字，无外部格式串

			std::size_t w = 0;
			for (std::size_t i = 0; a_fmt[i] != '\0';) {
				if (std::strncmp(a_fmt + i, "{n}", 3) == 0) {
					for (const char* p = num; *p != '\0' && w + 1 < a_outSize; ++p) {
						a_out[w++] = *p;
					}
					i += 3;
				} else if (w + 1 < a_outSize) {
					a_out[w++] = a_fmt[i++];
				} else {
					break;	// 缓冲区不够就截断，不越界
				}
			}
			a_out[w] = '\0';
		}

		void __stdcall Render()
		{
			if (!g_api.Text) {
				return;
			}

			g_font = g_api.GetFont ? g_api.GetFont() : nullptr;

			const auto& t = I18n::Get();
			auto&		cfg = Config::GetSingleton();

			static const std::string kTitle = std::string("LongLegSeatedFix ") + kVersionString;
			Txt(kTitle.c_str());
			TxtDim(t.desc1);
			TxtDim(t.desc2);
			Sep();

			bool enabled = cfg.enabled.load();
			if (g_api.Checkbox && g_api.Checkbox(t.enabled, &enabled)) {
				cfg.enabled = enabled;
				SaveConfig();
				if (!enabled) {
					// 关闭时把已修改的节点还回去。
					// 这里只投递请求，真正的写骨骼交给主线程 Poll 执行：
					// 菜单回调不一定运行在游戏主线程，直接改骨骼会与动画更新竞争。
					RequestRestore();
				}
			}
			Sep();

			const auto& en = I18n::For(I18n::Lang::English);

			// ===== 下半身：腿骨补偿 + 补偿强度 =====
			// 强度是"腿骨抵消多少"，放在这里比放在总开关下面更符合它实际作用的对象。
			bool lowerBody = cfg.compensateLowerBody.load();
			if (g_api.Checkbox && g_api.Checkbox(I18n::Or(t.lowerBody, en.lowerBody), &lowerBody)) {
				cfg.compensateLowerBody = lowerBody;
				SaveConfig();
				if (!lowerBody) {
					RequestRestore();	  // 关掉时把已经改过的腿骨写回去
				} else {
					RequestReapply();
				}
			}
			TxtDim(I18n::Or(t.lowerBodyHint, en.lowerBodyHint));

			// 强度滑块只在腿骨补偿开启时显示：关掉后它没有任何作用，显示出来只会让人误解
			if (lowerBody) {
				Txt(t.compensation);
				if (g_api.SliderFloat) {
					// 刻度 0-100 与 ini 的 iCompensation 完全一致，映射由 Config.h 的两个纯函数负责
					float dial = static_cast<float>(CompensationToDial(cfg.compensation.load()));
					if (g_api.SliderFloat("##compensation", &dial, 0.0f, 100.0f, "%.0f", 0)) {
						cfg.compensation = DialToCompensation(static_cast<int>(dial + 0.5f));
						MarkIniDirty();
					}
					FlushAfterSliderEdit();
				}
				// 两端含义合成一行，比原来三行灰字紧凑
				char compBuf[512]{};
				char minBuf[192]{};
				ExpandPercentToken(t.compMin, static_cast<int>(kMinCompensation * 100.0f + 0.5f), minBuf, sizeof(minBuf));
				std::snprintf(compBuf, sizeof(compBuf), "%s  %s", t.compFull, minBuf);
				TxtDim(compBuf);
				TxtDim(t.compHint);
			}
			Sep();

			// ===== 上半身：后仰与抬升 =====
			// 后仰放前面：它是常用项；抬升不常用且依附下半身补偿。
			// 后仰不依赖下半身补偿：它改的是倾角，骨盆不下降时也能单独使用。
			// 默认只对"上身可接触桌面"的座位生效（酒馆长凳、吧台凳），站姿还原。
			bool spinePitchOn = cfg.spinePitch.load();
			if (g_api.Checkbox && g_api.Checkbox(I18n::Or(t.spinePitch, en.spinePitch), &spinePitchOn)) {
				cfg.spinePitch = spinePitchOn;
				SaveConfig();
				RequestReapply();
			}
			TxtDim(I18n::Or(t.spinePitchHint, en.spinePitchHint));

			if (spinePitchOn && g_api.SliderFloat) {
				// 滑块没有独立标签字段，直接显示当前角度值即可（ImGui 的 format 已显示数值）
				float pitch = cfg.spinePitchDegrees.load();
				if (g_api.SliderFloat("##spinepitch", &pitch, -kMaxSpinePitch, kMaxSpinePitch, "%.1f", 0)) {
					cfg.spinePitchDegrees = pitch;
					MarkIniDirty();
					RequestReapply();
				}
				FlushAfterSliderEdit();
			}

			// 抬升量 = 骨盆下降量 × 比例，没有下半身补偿就没有"下降量"，所以它依附于下半身。
			if (lowerBody) {
				bool spineLiftOn = cfg.spineLift.load();
				if (g_api.Checkbox && g_api.Checkbox(I18n::Or(t.upperBody, en.upperBody), &spineLiftOn)) {
					cfg.spineLift = spineLiftOn;
					SaveConfig();
					RequestReapply();
				}
				TxtDim(I18n::Or(t.upperBodyHint, en.upperBodyHint));

				if (spineLiftOn) {
					Txt(I18n::Or(t.spineLift, en.spineLift));
				}
				if (spineLiftOn && g_api.SliderFloat) {
					float lift = static_cast<float>(cfg.spineLiftPercent.load());
					if (g_api.SliderFloat("##spinelift", &lift, 0.0f, 100.0f, "%.0f", 0)) {
						cfg.spineLiftPercent = std::clamp(static_cast<int>(lift + 0.5f), 0, 100);
						MarkIniDirty();
					}
					FlushAfterSliderEdit();
					TxtDim(I18n::Or(t.spineLiftHint, en.spineLiftHint));
				}
			} else {
				// 下半身关着时直接说明依赖关系，而不是把复选框摆在那里点了没反应
				TxtDim(I18n::Or(t.upperBodyNeedsLower, en.upperBodyNeedsLower));
			}
			Sep();

			bool ridingOn = cfg.applyWhileRiding.load();
			if (g_api.Checkbox && g_api.Checkbox(t.riding, &ridingOn)) {
				cfg.applyWhileRiding = ridingOn;
				SaveConfig();
				if (!ridingOn) {
					// 只有确实在马背上时才需要还原——此时的补偿是由"骑乘"条件触发的。
					// 坐在椅子上关掉本开关若也还原，会看到腿长弹回原值再被重新补偿，表现为闪一下。
					if (auto* player = RE::PlayerCharacter::GetSingleton(); player && player->IsOnMount()) {
						RequestRestore();
					}
				}
			}
			// 骑乘的两行说明合成一行
			char ridingBuf[512]{};
			std::snprintf(ridingBuf, sizeof(ridingBuf), "%s%s", t.ridingHint1, t.ridingHint2);
			TxtDim(ridingBuf);
			Sep();

			// 界面语言：下拉框，默认 Auto（跟随系统）
			Txt(t.languageLabel);
			if (g_api.ComboStr) {
				int idx = I18n::IndexForSetting(cfg.language);
				if (g_api.PushItemWidth) {
					g_api.PushItemWidth(LanguageComboWidth());	   // 只留够最长语言名的宽度
				}
				// 语言数超过 12 项时让列表滚动，避免弹出层超出面板
				const int popupHeight = std::min(I18n::kLanguageCount, 12);
				if (g_api.ComboStr("##language", &idx, I18n::NativeNames(), I18n::kLanguageCount, popupHeight)) {
					ApplyLanguage(idx);
				}
				if (g_api.PopItemWidth) {
					g_api.PopItemWidth();
				}
			}
			Sep();

			// 诊断模式刻意不放进菜单：普通用户误勾后会以为插件失效。
			// 仅保留 ini 键 bDiagnosticOnly，供排障时手动开启。
			TxtDim(t.changes);
			TxtDim(t.seeLog);

			// 滑块停止拖动 200ms 后把改动落盘；每帧调用，开销只有一次时间比较
			FlushIniIfIdle();
		}

		template <class T>
		bool Resolve(HMODULE a_mod, const char* a_name, T& a_out)
		{
			a_out = reinterpret_cast<T>(GetProcAddress(a_mod, a_name));
			return a_out != nullptr;
		}
	}

	void InstallUI()
	{
		auto& cfg = Config::GetSingleton();

		const auto lang = I18n::Init(cfg.language);
		SKSE::log::info("ui language: {} (sLanguage={}, system langid=0x{:04X})",
			I18n::LangCode(lang), cfg.language, GetUserDefaultUILanguage());

		HMODULE mod = GetModuleHandleA("SKSEMenuFramework.dll");
		if (!mod) {
			// 未安装菜单框架：不注册菜单，核心功能照常工作
			SKSE::log::info("SKSE Menu Framework not loaded, menu skipped");
			return;
		}

		int missing = 0;
		missing += Resolve(mod, "AddSectionItem", g_addSectionItem) ? 0 : 1;
		missing += Resolve(mod, "igCheckbox", g_api.Checkbox) ? 0 : 1;
		missing += Resolve(mod, "igText", g_api.Text) ? 0 : 1;
		missing += Resolve(mod, "igTextDisabled", g_api.TextDisabled) ? 0 : 1;
		missing += Resolve(mod, "igSeparator", g_api.Separator) ? 0 : 1;

		if (missing > 0) {
			SKSE::log::warn("SKSE Menu Framework present but {} symbol(s) missing, menu skipped", missing);
			return;
		}

		// 滑块与按钮是可选控件：缺失时菜单照常注册，只是少对应控件
		if (!Resolve(mod, "igSliderFloat", g_api.SliderFloat)) {
			SKSE::log::warn("igSliderFloat not exported; compensation slider disabled");
		}
		if (!Resolve(mod, "igIsItemDeactivatedAfterEdit", g_api.IsItemDeactivatedAfterEdit)) {
			SKSE::log::warn("igIsItemDeactivatedAfterEdit not exported; ini writes fall back to the 200 ms idle flush");
		}
		if (!Resolve(mod, "igCombo_Str_arr", g_api.ComboStr)) {
			SKSE::log::warn("igCombo_Str_arr not exported; language switch disabled");
		}
		Resolve(mod, "igPushItemWidth", g_api.PushItemWidth);
		Resolve(mod, "igPopItemWidth", g_api.PopItemWidth);
		// 字体度量：缺失时只影响下拉框宽度（退回按字号估算），不影响核心功能
		if (!Resolve(mod, "igGetFontSize", g_api.GetFontSize) ||
			!Resolve(mod, "igGetFrameHeight", g_api.FrameHeight) ||
			!Resolve(mod, "igGetFont", g_api.GetFont) ||
			!Resolve(mod, "ImFont_GetCharAdvance", g_api.CharAdvance)) {
			SKSE::log::warn("font measurement symbols incomplete; combo width falls back to estimate");
		}

		g_addSectionItem("LongLegSeatedFix/General", &Render);
		SKSE::log::info("menu registered under LongLegSeatedFix/General");
	}
}
