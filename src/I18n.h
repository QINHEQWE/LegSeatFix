#pragma once

#include "pch.h"

#include <cctype>

// 菜单文案本地化。
// 语言识别以**系统语言**为准（GetUserDefaultUILanguage），
// 而不是游戏语言：玩家常用英文版游戏配中文系统，此时界面应显示中文。
namespace LongLegSeatedFix::I18n
{
	struct Strings
	{
		const char* desc1;
		const char* desc2;
		const char* enabled;
		const char* compensation;
		const char* compFull;
		const char* compMin;	 // 0 刻度的说明；UI 仍支持可选的 {n} 占位符。
							 // 刻意不用 printf 格式串：译文是纯数据，出现 %s 也不该有格式语义。
		const char* compHint;
		const char* riding;
		const char* ridingHint1;
		const char* ridingHint2;
		const char* changes;
		const char* seeLog;
		const char* languageLabel;
		// 以下为新增项。放在结构体末尾，旧语言表不填时为 nullptr，
		// UI 端用 Fallback() 回退到英文，不必一次性同步 17 种译文。
		const char* lowerBody;		 // 下半身补偿开关
		const char* lowerBodyHint;
		const char* upperBody;		 // 上半身补偿开关
		const char* upperBodyHint;
		const char* spineLift;		 // 抬升比例
		const char* spineLiftHint;
		const char* spinePitch;		 // 后仰角度
		const char* spinePitchHint;
		const char* upperBodyNeedsLower;	// 下半身关着时的说明
	};

	enum class Lang
	{
		English,
		ChineseSimplified,
		ChineseTraditional,
		Japanese,
		Korean,
		German,
		French,
		Italian,
		Spanish,
		Polish,
		Russian,
		PortugueseBrazil,
		PortuguesePortugal,
		Hungarian,
		Turkish,
		Ukrainian,
		Arabic
	};

	inline const char* LangCode(Lang a_lang)
	{
		switch (a_lang) {
		case Lang::ChineseSimplified: return "zhs";
		case Lang::ChineseTraditional: return "zht";
		case Lang::Japanese: return "ja";
		case Lang::Korean: return "ko";
		case Lang::German: return "de";
		case Lang::French: return "fr";
		case Lang::Italian: return "it";
		case Lang::Spanish: return "es";
		case Lang::Polish: return "pl";
		case Lang::Russian: return "ru";
		case Lang::PortugueseBrazil: return "ptbr";
		case Lang::PortuguesePortugal: return "pt";
		case Lang::Hungarian: return "hu";
		case Lang::Turkish: return "tr";
		case Lang::Ukrainian: return "uk";
		case Lang::Arabic: return "ar";
		default: return "en";
		}
	}

	inline bool EqualsNoCase(std::string_view a_lhs, std::string_view a_rhs)
	{
		if (a_lhs.size() != a_rhs.size()) {
			return false;
		}
		for (std::size_t i = 0; i < a_lhs.size(); ++i) {
			const char l = static_cast<char>(std::tolower(static_cast<unsigned char>(a_lhs[i])));
			const char r = static_cast<char>(std::tolower(static_cast<unsigned char>(a_rhs[i])));
			if (l != r) {
				return false;
			}
		}
		return true;
	}

	// 系统语言 → 支持的语言。中文按 SUBLANG 区分简繁，葡萄牙语按 SUBLANG 区分巴西/葡萄牙。
	inline Lang DetectFromSystem()
	{
		const LANGID id = GetUserDefaultUILanguage();
		const WORD   primary = PRIMARYLANGID(id);
		const WORD   sub = SUBLANGID(id);

		switch (primary) {
		case LANG_CHINESE:
			if (sub == SUBLANG_CHINESE_SIMPLIFIED || sub == SUBLANG_CHINESE_SINGAPORE) {
				return Lang::ChineseSimplified;
			}
			return Lang::ChineseTraditional;
		case LANG_JAPANESE: return Lang::Japanese;
		case LANG_KOREAN: return Lang::Korean;
		case LANG_GERMAN: return Lang::German;
		case LANG_FRENCH: return Lang::French;
		case LANG_ITALIAN: return Lang::Italian;
		case LANG_SPANISH: return Lang::Spanish;
		case LANG_POLISH: return Lang::Polish;
		case LANG_RUSSIAN: return Lang::Russian;
		case LANG_PORTUGUESE:
			// 0x01 = 巴西，0x02 = 葡萄牙
			return (sub == SUBLANG_PORTUGUESE_BRAZILIAN) ? Lang::PortugueseBrazil : Lang::PortuguesePortugal;
		case LANG_HUNGARIAN: return Lang::Hungarian;
		case LANG_TURKISH: return Lang::Turkish;
		case LANG_UKRAINIAN: return Lang::Ukrainian;
		case LANG_ARABIC: return Lang::Arabic;
		default: return Lang::English;
		}
	}

	inline Lang FromCode(std::string_view a_code)
	{
		if (EqualsNoCase(a_code, "zhs") || EqualsNoCase(a_code, "zh-cn") || EqualsNoCase(a_code, "zh_hans")) {
			return Lang::ChineseSimplified;
		}
		if (EqualsNoCase(a_code, "zht") || EqualsNoCase(a_code, "zh-tw") || EqualsNoCase(a_code, "zh_hant")) {
			return Lang::ChineseTraditional;
		}
		if (EqualsNoCase(a_code, "ja")) { return Lang::Japanese; }
		if (EqualsNoCase(a_code, "ko")) { return Lang::Korean; }
		if (EqualsNoCase(a_code, "de")) { return Lang::German; }
		if (EqualsNoCase(a_code, "fr")) { return Lang::French; }
		if (EqualsNoCase(a_code, "it")) { return Lang::Italian; }
		if (EqualsNoCase(a_code, "es")) { return Lang::Spanish; }
		if (EqualsNoCase(a_code, "pl")) { return Lang::Polish; }
		if (EqualsNoCase(a_code, "ru")) { return Lang::Russian; }
		if (EqualsNoCase(a_code, "ptbr") || EqualsNoCase(a_code, "pt-br")) { return Lang::PortugueseBrazil; }
		if (EqualsNoCase(a_code, "pt") || EqualsNoCase(a_code, "pt-pt")) { return Lang::PortuguesePortugal; }
		if (EqualsNoCase(a_code, "hu")) { return Lang::Hungarian; }
		if (EqualsNoCase(a_code, "tr")) { return Lang::Turkish; }
		if (EqualsNoCase(a_code, "uk")) { return Lang::Ukrainian; }
		if (EqualsNoCase(a_code, "ar")) { return Lang::Arabic; }
		return Lang::English;
	}

	// 菜单语言切换用的顺序表：auto 排第一，其余按常用度排列
	inline constexpr const char* kLanguageCodes[]{
		"auto", "zhs", "zht", "en", "ja", "ko", "de", "fr", "it",
		"es", "pl", "ru", "ptbr", "pt", "hu", "tr", "uk", "ar"
	};
	inline constexpr int kLanguageCount = static_cast<int>(std::size(kLanguageCodes));

	inline int IndexOfCode(std::string_view a_code)
	{
		for (int i = 0; i < kLanguageCount; ++i) {
			if (EqualsNoCase(a_code, kLanguageCodes[i])) {
				return i;
			}
		}
		return 0;	// 未知值退回 auto
	}

	// 列表显示名，顺序与 kLanguageCodes 一一对应。
	// 一律用该语言自己的写法；韩文/西里尔/阿拉伯文这类字形菜单字体不带的，
	// 在括号里补语言代码，缺字时至少还能靠代码认出来。
	inline const char* const* NativeNames()
	{
		static const char* const kNames[]{
			"Auto", "简体中文", "繁體中文", "English", "日本語", "한국어 (KO)",
			"Deutsch", "Français", "Italiano", "Español", "Polski", "Русский (RU)",
			"Português (BR)", "Português (PT)", "Magyar", "Türkçe", "Українська (UA)", "العربية (AR)"
		};
		static_assert(std::size(kNames) == static_cast<std::size_t>(kLanguageCount),
			"语言名表与语言代码表长度必须一致");
		return kNames;
	}

	// ini 的 sLanguage 可能是别名（zh-cn / zh-tw / pt-br / pt-pt），
	// 下拉框必须按解析后的语言定位，否则会显示成 Auto 而界面其实是中文。
	inline int IndexForSetting(std::string_view a_setting)
	{
		if (a_setting.empty() || EqualsNoCase(a_setting, "auto")) {
			return 0;
		}
		return IndexOfCode(LangCode(FromCode(a_setting)));
	}

	// 新增文案在旧语言表里是 nullptr，统一回退到英文，避免出现空白标签
	inline const char* Or(const char* a_value, const char* a_fallback)
	{
		return a_value ? a_value : a_fallback;
	}

	inline const Strings& For(Lang a_lang)
	{
		static const Strings kEnglish{
			"Compensates RaceMenu preset leg-bone Z offsets while seated.",
			"Standing proportions are left untouched.",
			"Master switch",
			"Compensation strength",
			"100 = fully cancel the offset (sits lowest).",
			"0 = no compensation at all (sits highest).",
			"Lower the value if the buttocks sink into the seat.",
			"Apply while riding",
			"Riding has no ground contact, so this only shortens the legs",
			"and raises the dangling feet.",
			"Changes apply immediately and are saved to the ini.",
			"See SKSE/LongLegSeatedFix.log for details.",
			"Language",
			"Lower body",
			"Cancels the leg-bone offset so the pelvis lands on the seat.",
			"Upper body lift",
			"Raises the torso to standing height. Lengthens the waist.",
			"Lift amount",
			"How much of the pelvis drop the torso takes back.",
			"Upper body lean",
			"Tilting back only takes effect on seats facing a table or counter (tavern benches, bar stools).",
			"Upper body lift needs lower body compensation."
		};

		static const Strings kChineseSimplified{
			"坐下时抵消 RaceMenu 预设的腿部骨骼 Z 轴偏移。",
			"站立时的身体比例完全保留。",
			"总开关",
			"补偿强度",
			"100 = 完全抵消偏移（坐得最低）。",
			"0 = 完全不抵消（坐得最高）。",
			"臀部若陷进椅面，就把数值调低。",
			"骑马时同样生效",
			"骑马没有落地接触，此项只缩短小腿、",
			"把下垂的双脚抬高。",
			"改动立即生效并写回 ini。",
			"详情见 SKSE/LongLegSeatedFix.log。",
			"界面语言",
			"下半身补偿",
			"抵消腿部骨骼偏移，让骨盆落到椅面上。",
			"上半身抬升",
			"把上半身抬回站立高度，会拉长腰。",
			"抬升比例",
			"骨盆下降量里由上半身承担多少。",
			"上半身后仰",
			"后仰只对朝向桌/台面的座位生效（酒馆长凳、吧台凳）。",
			"上半身抬升需要先开启下半身补偿。"
		};

		static const Strings kChineseTraditional{
			"坐下時抵銷 RaceMenu 預設的腿部骨骼 Z 軸偏移。",
			"站立時的身體比例完全保留。",
			"啟用",
			"補償強度",
			"100 = 完全抵銷偏移（坐得最低）。",
			"0 = 完全不抵銷（坐得最高）。",
			"臀部若陷進椅面，就把數值調低。",
			"騎馬時同樣生效",
			"騎馬沒有落地接觸，此項只縮短小腿、",
			"把下垂的雙腳抬高。",
			"改動立即生效並寫回 ini。",
			"詳情見 SKSE/LongLegSeatedFix.log。",
			"介面語言",
			"下半身補償",
			"抵銷腿部骨骼偏移，讓骨盆落到椅面上。",
			"上半身抬升",
			"把上半身抬回站立高度，會拉長腰。",
			"抬升比例",
			"骨盆下降量裡由上半身承擔多少。",
			"上半身後仰",
			"後仰只對朝向桌/檯面的座位生效（酒館長凳、吧台凳）。",
			"上半身抬升需要先開啟下半身補償。"
		};

		static const Strings kJapanese{
			"着席時に RaceMenu プリセットの脚ボーン Z オフセットを打ち消します。",
			"立位時のプロポーションはそのままです。",
			"有効",
			"補正の強さ",
			"100 = オフセットを完全に打ち消す（最も低く座る）。",
			"0 = まったく打ち消さない（最も高く座る）。",
			"臀部が座面に沈む場合は値を下げてください。",
			"騎乗時にも適用",
			"騎乗時は接地していないため、脚が短くなるだけで",
			"垂れた足が持ち上がります。",
			"変更は即時反映され、ini に保存されます。",
			"詳細は SKSE/LongLegSeatedFix.log を参照。",
			"表示言語",
			"下半身の補正",
			"脚の骨のオフセットを打ち消し、骨盤を座面に下ろします。",
			"上半身の持ち上げ",
			"上半身を立ち姿勢の高さに戻します。腰が伸びます。",
			"持ち上げ量",
			"骨盤の下がり分を上半身がどれだけ受け持つか。",
			"上半身の後傾",
			"後傾すると角度で高さの差を埋めるので、腰の変形が少なくなります。",
			"上半身の持ち上げには下半身の補正が必要です。"
		};

		static const Strings kKorean{
			"앉을 때 RaceMenu 프리셋의 다리 본 Z 오프셋을 상쇄합니다.",
			"서 있을 때의 비율은 그대로 유지됩니다.",
			"사용",
			"보정 강도",
			"100 = 오프셋을 완전히 상쇄 (가장 낮게 앉음).",
			"0 = 전혀 상쇄하지 않음 (가장 높게 앉음).",
			"엉덩이가 좌면에 파묻히면 값을 낮추세요.",
			"승마 중에도 적용",
			"승마 중에는 지면 접촉이 없어 다리만 짧아지고",
			"늘어진 발이 올라갑니다.",
			"변경 사항은 즉시 적용되고 ini에 저장됩니다.",
			"자세한 내용은 SKSE/LongLegSeatedFix.log 참고.",
			"언어",
			"하체 보정",
			"다리 뼈 오프셋을 상쇄해 골반이 좌면에 닿도록 합니다.",
			"상체 들어올리기",
			"상체를 서 있는 높이로 되돌립니다. 허리가 길어집니다.",
			"들어올림 비율",
			"골반이 내려간 만큼 상체가 얼마나 되돌릴지.",
			"상체 젖히기",
			"뒤로 젖히면 각도로 높이 차를 메우므로 허리 변형이 적습니다.",
			"상체 들어올리기는 하체 보정이 먼저 필요합니다."
		};

		static const Strings kGerman{
			"Hebt beim Sitzen die Z-Verschiebung der Beinknochen aus RaceMenu-Presets auf.",
			"Die Proportionen im Stand bleiben unverändert.",
			"Aktiviert",
			"Korrekturstärke",
			"100 = Verschiebung vollständig aufheben (sitzt am tiefsten).",
			"0 = keine Aufhebung (sitzt am höchsten).",
			"Wert verringern, wenn das Gesäß im Sitz versinkt.",
			"Auch im Sattel anwenden",
			"Im Sattel gibt es keinen Bodenkontakt, daher werden nur die Beine kürzer",
			"und die herabhängenden Füße angehoben.",
			"Änderungen wirken sofort und werden in die ini geschrieben.",
			"Details siehe SKSE/LongLegSeatedFix.log.",
			"Sprache",
			"Unterkörper",
			"Hebt den Bein-Knochenversatz auf, damit das Becken auf dem Sitz landet.",
			"Oberkörper anheben",
			"Hebt den Oberkörper auf Stehhöhe. Verlängert die Taille.",
			"Anhebung",
			"Wie viel des Beckenabsinkens der Oberkörper zurücknimmt.",
			"Oberkörper lehnen",
			"Zurücklehnen überbrückt den Rest der Höhendifferenz mit weniger Taille-Streckung.",
			"Oberkörper anheben erfordert Unterkörper-Ausgleich."
		};

		static const Strings kFrench{
			"Annule le décalage Z des os de jambe des presets RaceMenu en position assise.",
			"Les proportions debout restent intactes.",
			"Activé",
			"Force de compensation",
			"100 = annuler entièrement le décalage (assise la plus basse).",
			"0 = aucune annulation (assise la plus haute).",
			"Diminuez la valeur si les fesses s'enfoncent dans le siège.",
			"Appliquer aussi à cheval",
			"À cheval, il n'y a pas de contact au sol : cela raccourcit seulement les jambes",
			"et remonte les pieds pendants.",
			"Les changements s'appliquent immédiatement et sont enregistrés dans l'ini.",
			"Détails dans SKSE/LongLegSeatedFix.log.",
			"Langue",
			"Bas du corps",
			"Annule le décalage des os des jambes pour que le bassin repose sur l'assise.",
			"Haut du corps",
			"Remonte le torse à hauteur debout. Allonge la taille.",
			"Quantité de levée",
			"Part de la descente du bassin reprise par le torse.",
			"Inclinaison du haut du corps",
			"Se pencher en arrière comble l'écart de hauteur avec moins d'étirement de la taille.",
			"La levée du haut du corps nécessite la compensation du bas du corps."
		};

		static const Strings kItalian{
			"Annulla lo scostamento Z delle ossa delle gambe dei preset RaceMenu da seduti.",
			"Le proporzioni in piedi restano invariate.",
			"Attivo",
			"Intensità compensazione",
			"100 = annulla completamente lo scostamento (seduta più bassa).",
			"0 = nessuna compensazione (seduta più alta).",
			"Riduci il valore se i glutei affondano nel sedile.",
			"Applica anche a cavallo",
			"A cavallo non c'è contatto col suolo: accorcia solo le gambe",
			"e solleva i piedi penzolanti.",
			"Le modifiche hanno effetto immediato e vengono salvate nell'ini.",
			"Dettagli in SKSE/LongLegSeatedFix.log.",
			"Lingua",
			"Parte inferiore",
			"Annulla lo scostamento delle ossa delle gambe così il bacino si posa sul sedile.",
			"Parte superiore",
			"Rialza il busto all'altezza in piedi. Allunga la vita.",
			"Quantità di sollevamento",
			"Quanto dell'abbassamento del bacino il busto recupera.",
			"Inclinazione del busto",
			"Inclinarsi indietro copre il dislivello con meno allungamento della vita.",
			"Il sollevamento della parte superiore richiede la compensazione di quella inferiore."
		};

		static const Strings kSpanish{
			"Anula el desfase Z de los huesos de la pierna de los presets de RaceMenu al sentarse.",
			"Las proporciones de pie no se modifican.",
			"Activado",
			"Intensidad de compensación",
			"100 = anular por completo el desfase (se sienta más bajo).",
			"0 = sin anulación (se sienta más alto).",
			"Baja el valor si los glúteos se hunden en el asiento.",
			"Aplicar también a caballo",
			"A caballo no hay contacto con el suelo: solo acorta las piernas",
			"y eleva los pies colgantes.",
			"Los cambios se aplican al instante y se guardan en el ini.",
			"Detalles en SKSE/LongLegSeatedFix.log.",
			"Idioma",
			"Parte inferior",
			"Anula el desfase de los huesos de las piernas para que la pelvis se apoye en el asiento.",
			"Parte superior",
			"Sube el torso a la altura de pie. Alarga la cintura.",
			"Cantidad de elevación",
			"Cuánto del descenso de la pelvis recupera el torso.",
			"Inclinación del torso",
			"Echarse atrás cubre la diferencia de altura con menos estiramiento de cintura.",
			"La elevación de la parte superior requiere la compensación de la inferior."
		};

		static const Strings kPolish{
			"Znosi przesunięcie Z kości nóg z presetów RaceMenu podczas siedzenia.",
			"Proporcje w pozycji stojącej pozostają bez zmian.",
			"Włączone",
			"Siła kompensacji",
			"100 = całkowicie znosi przesunięcie (najniższe siedzenie).",
			"0 = całkowity brak znoszenia (najwyższe siedzenie).",
			"Zmniejsz wartość, jeśli pośladki zapadają się w siedzenie.",
			"Stosuj także w siodle",
			"W siodle nie ma kontaktu z podłożem, więc skraca tylko nogi",
			"i podnosi zwisające stopy.",
			"Zmiany działają natychmiast i są zapisywane w ini.",
			"Szczegóły w SKSE/LongLegSeatedFix.log.",
			"Język",
			"Dolna część ciała",
			"Anuluje przesunięcie kości nóg, aby miednica osiadła na siedzisku.",
			"Górna część ciała",
			"Podnosi tułów do wysokości stojącej. Wydłuża talię.",
			"Wielkość podniesienia",
			"Jaką część opadnięcia miednicy przejmuje tułów.",
			"Pochylenie tułowia",
			"Odchylenie do tyłu niweluje różnicę wysokości mniejszym rozciągnięciem talii.",
			"Podniesienie górnej części wymaga kompensacji dolnej."
		};

		static const Strings kRussian{
			"Убирает смещение Z костей ног из пресетов RaceMenu в положении сидя.",
			"Пропорции в положении стоя не изменяются.",
			"Включено",
			"Сила компенсации",
			"100 = полностью убрать смещение (самая низкая посадка).",
			"0 = совсем не убирать смещение (самая высокая посадка).",
			"Уменьшите значение, если ягодицы утопают в сиденье.",
			"Применять и верхом",
			"Верхом нет контакта с землёй, поэтому ноги просто укорачиваются,",
			"а свисающие ступни поднимаются.",
			"Изменения применяются сразу и сохраняются в ini.",
			"Подробности в SKSE/LongLegSeatedFix.log.",
			"Язык",
			"Нижняя часть тела",
			"Убирает смещение костей ног, чтобы таз опустился на сиденье.",
			"Верхняя часть тела",
			"Поднимает торс до высоты стоя. Удлиняет талию.",
			"Величина подъёма",
			"Какую часть просадки таза компенсирует торс.",
			"Наклон торса",
			"Наклон назад закрывает разницу высоты с меньшим растяжением талии.",
			"Для подъёма верхней части нужна компенсация нижней."
		};

		static const Strings kPortugueseBrazil{
			"Anula o deslocamento Z dos ossos da perna dos presets do RaceMenu ao sentar.",
			"As proporções em pé não são alteradas.",
			"Ativado",
			"Intensidade da compensação",
			"100 = anular totalmente o deslocamento (senta mais baixo).",
			"0 = sem anulação (senta mais alto).",
			"Diminua o valor se os glúteos afundarem no assento.",
			"Aplicar também montado",
			"Montado não há contato com o solo: apenas encurta as pernas",
			"e levanta os pés pendurados.",
			"As alterações têm efeito imediato e são salvas no ini.",
			"Detalhes em SKSE/LongLegSeatedFix.log.",
			"Idioma",
			"Parte inferior",
			"Anula o deslocamento dos ossos das pernas para a pelve assentar no assento.",
			"Parte superior",
			"Eleva o tronco à altura de pé. Alonga a cintura.",
			"Quantidade de elevação",
			"Quanto do abaixamento da pelve o tronco recupera.",
			"Inclinação do tronco",
			"Inclinar para trás cobre a diferença de altura com menos alongamento da cintura.",
			"A elevação da parte superior exige a compensação da inferior."
		};

		static const Strings kPortuguesePortugal{
			"Anula o desvio Z dos ossos da perna dos presets do RaceMenu quando está sentado.",
			"As proporções de pé mantêm-se inalteradas.",
			"Ativado",
			"Intensidade da compensação",
			"100 = anular totalmente o desvio (senta-se mais baixo).",
			"0 = sem anulação (senta-se mais alto).",
			"Reduza o valor se as nádegas afundarem no assento.",
			"Aplicar também a cavalo",
			"A cavalo não há contacto com o solo, por isso apenas encurta as pernas",
			"e eleva os pés pendentes.",
			"As alterações aplicam-se de imediato e são guardadas no ini.",
			"Detalhes em SKSE/LongLegSeatedFix.log.",
			"Idioma",
			"Parte inferior",
			"Anula o desvio dos ossos das pernas para a bacia assentar no assento.",
			"Parte superior",
			"Eleva o tronco à altura de pé. Alonga a cintura.",
			"Quantidade de elevação",
			"Quanto do abaixamento da bacia o tronco recupera.",
			"Inclinação do tronco",
			"Inclinar para trás cobre a diferença de altura com menos alongamento da cintura.",
			"A elevação da parte superior exige a compensação da inferior."
		};

		static const Strings kHungarian{
			"Ülés közben semlegesíti a RaceMenu-előbeállítások lábcsontjainak Z-eltolását.",
			"Álló helyzetben az arányok változatlanok maradnak.",
			"Bekapcsolva",
			"Korrekció erőssége",
			"100 = az eltolás teljes semlegesítése (legalacsonyabb ülés).",
			"0 = nincs semlegesítés (legmagasabb ülés).",
			"Csökkentse az értéket, ha a fenék besüpped az ülésbe.",
			"Nyeregben is alkalmazza",
			"Nyeregben nincs talajérintkezés, ezért csak rövidíti a lábakat,",
			"a lógó lábak pedig felemelkednek.",
			"A módosítások azonnal életbe lépnek, és beíródnak az ini fájlba.",
			"Részletek: SKSE/LongLegSeatedFix.log.",
			"Nyelv",
			"Alsó test",
			"Semlegesíti a lábcsonthoz tartozó eltolást, hogy a medence az ülőkére kerüljön.",
			"Felső test",
			"Felemeli a törzset álló magasságra. Megnyújtja a derekat.",
			"Emelés mértéke",
			"A medence süllyedésének mekkora részét veszi át a törzs.",
			"Törzs hátradöntése",
			"A hátradőlés szöggel hidalja át a magasságkülönbséget, kevesebb deréknyúlással.",
			"A felső test emeléséhez alsó test kompenzáció kell."
		};

		static const Strings kTurkish{
			"Otururken RaceMenu ön ayarlarındaki bacak kemiği Z kaymasını sıfırlar.",
			"Ayakta dururken vücut oranları korunur.",
			"Etkin",
			"Dengeleme gücü",
			"100 = kaymayı tamamen sıfırla (en alçak oturuş).",
			"0 = hiç sıfırlama yok (en yüksek oturuş).",
			"Kalçalar koltuğa gömülüyorsa değeri düşürün.",
			"At üstünde de uygula",
			"At üstünde zemine temas yoktur; bu yalnızca bacakları kısaltır",
			"ve sarkan ayakları yukarı kaldırır.",
			"Değişiklikler anında uygulanır ve ini dosyasına yazılır.",
			"Ayrıntılar: SKSE/LongLegSeatedFix.log.",
			"Dil",
			"Alt gövde",
			"Bacak kemiği kaymasını iptal ederek leğen kemiğinin oturağa oturmasını sağlar.",
			"Üst gövde",
			"Gövdeyi ayakta durma yüksekliğine kaldırır. Beli uzatır.",
			"Kaldırma miktarı",
			"Leğen kemiği düşüşünün ne kadarını gövdenin geri aldığı.",
			"Üst gövde eğimi",
			"Geriye yaslanmak yükseklik farkını daha az bel gerginliğiyle kapatır.",
			"Üst gövde kaldırma için alt gövde telafisi gerekir."
		};

		static const Strings kUkrainian{
			"Усуває зсув Z кісток ніг із пресетів RaceMenu у положенні сидячи.",
			"Пропорції в положенні стоячи не змінюються.",
			"Увімкнено",
			"Сила компенсації",
			"100 = повністю усунути зсув (найнижча посадка).",
			"0 = зовсім не прибирати зсув (найвища посадка).",
			"Зменште значення, якщо сідниці занурюються в сидіння.",
			"Застосовувати й верхи",
			"Верхи немає контакту із землею, тому ноги лише коротшають,",
			"а звисаючі ступні піднімаються.",
			"Зміни застосовуються одразу й зберігаються в ini.",
			"Подробиці в SKSE/LongLegSeatedFix.log.",
			"Мова",
			"Нижня частина тіла",
			"Скасовує зміщення кісток ніг, щоб таз сів на сидіння.",
			"Верхня частина тіла",
			"Піднімає торс до висоти стояння. Подовжує талію.",
			"Величина підйому",
			"Яку частину просідання таза компенсує торс.",
			"Нахил торса",
			"Нахил назад закриває різницю висоти з меншим розтягом талії.",
			"Для підйому верхньої частини потрібна компенсація нижньої."
		};

		static const Strings kArabic{
			"يعوّض إزاحة Z لعظام الساق في إعدادات RaceMenu المسبقة أثناء الجلوس.",
			"تبقى نسب الجسم في وضع الوقوف دون تغيير.",
			"مُفعّل",
			"قوة التعويض",
			"100 = إلغاء الإزاحة بالكامل (أدنى جلسة).",
			"0 = بدون تعويض إطلاقًا (أعلى جلسة).",
			"خفّض القيمة إذا غاصت الأرداف في المقعد.",
			"التطبيق أثناء الركوب أيضًا",
			"أثناء الركوب لا يوجد تلامس مع الأرض، لذا يقصّر الساقين فقط",
			"ويرفع القدمين المتدليتين.",
			"تُطبَّق التغييرات فورًا وتُحفظ في ملف ini.",
			"التفاصيل في SKSE/LongLegSeatedFix.log.",
			"اللغة",
			"الجزء السفلي",
			"يلغي إزاحة عظام الساقين حتى تستقر الحوض على المقعد.",
			"الجزء العلوي",
			"يرفع الجذع إلى ارتفاع الوقوف. يطيل الخصر.",
			"مقدار الرفع",
			"كم من انخفاض الحوض يستعيده الجذع.",
			"ميل الجزء العلوي",
			"الميل للخلف يغطي فرق الارتفاع بتمدد أقل للخصر.",
			"رفع الجزء العلوي يتطلب تعويض الجزء السفلي."
		};

		switch (a_lang) {
		case Lang::ChineseSimplified: return kChineseSimplified;
		case Lang::ChineseTraditional: return kChineseTraditional;
		case Lang::Japanese: return kJapanese;
		case Lang::Korean: return kKorean;
		case Lang::German: return kGerman;
		case Lang::French: return kFrench;
		case Lang::Italian: return kItalian;
		case Lang::Spanish: return kSpanish;
		case Lang::Polish: return kPolish;
		case Lang::Russian: return kRussian;
		case Lang::PortugueseBrazil: return kPortugueseBrazil;
		case Lang::PortuguesePortugal: return kPortuguesePortugal;
		case Lang::Hungarian: return kHungarian;
		case Lang::Turkish: return kTurkish;
		case Lang::Ukrainian: return kUkrainian;
		case Lang::Arabic: return kArabic;
		default: return kEnglish;
		}
	}

	inline Lang g_lang{ Lang::English };

	inline const Strings& Get()
	{
		return For(g_lang);
	}

	// a_setting 为 ini 的 sLanguage：auto / 语言代码
	inline Lang Init(const std::string& a_setting)
	{
		if (a_setting.empty() || EqualsNoCase(a_setting, "auto")) {
			g_lang = DetectFromSystem();
		} else {
			g_lang = FromCode(a_setting);
		}
		return g_lang;
	}
}
