// Voice Casting - Metamagic: modifier words said with an incantation that change the cast.
// "magna ka zuka" is a stronger Sparks; "vasta longa la duza" a wider, longer Sun Fire.
//
// Words can be said, taught by items, required by perks, or applied by themselves while an item is
// worn or carried or a perk is held. The words used are shown on screen in a script and colour of
// the player's choosing, on the subtitle line as they are said, before the spell goes off.
//
// The words come from Data/SKSE/Plugins/VoiceCastingMetamagic.json and from any .json other mods
// drop into Data/SKSE/Plugins/VoiceCastingMetamagic/. Neither is ever written: changes made in
// game (Voice Casting's MCM, Add-ons, Metamagic) are kept in the save, per character.
//
// It uses only Voice Casting's public API (VoiceCastingAPI.h): RegisterModifier for the words, a
// "precast" hook that turns the words into the cast's values, AddMenuPage for its settings and
// Show for the display.

#include "VoiceCastingAddon.h"

namespace
{
	using namespace vcsub;

	constexpr auto kConfigPath = "Data/SKSE/Plugins/VoiceCastingMetamagic.json";
	constexpr auto kDropFolder = "Data/SKSE/Plugins/VoiceCastingMetamagic/";
	constexpr auto kOwner = "VoiceCastingMetamagic";

	struct Modifier
	{
		std::string id;
		std::string words;
		bool        enabled = true;
		float       magnitude = 1.0f;
		float       duration = 1.0f;
		float       area = 1.0f;
		float       range = 1.0f;
		float       cost = 1.0f;
		float       experience = 1.0f;
		float       burstSeconds = 1.0f;  // multiplier on a concentration spell's burst length
		int         count = 1;            // casts: multiplied in
		int         minSkill = 0;         // the spell's school skill it needs
		bool        dualCast = false;     // 0.14.0: a dual cast, for those with the school's Dual Casting perk
		Access      access;
	};

	struct Config
	{
		std::vector<Modifier> modifiers;
		bool                  wordsAfterIncantation = false;
		bool                  repeatsStack = true;
		int                   maxPerCast = 0;
		int                   combatLimit = 0;
		bool                  overLimitCancels = false;
		std::string           overLimitReason = "you can't shape more magic this fight";
		bool                  unmetSkillCancels = false;
		std::string           unmetSkillReason = "you lack the skill to shape it so";
		float holdSeconds = 5.0f;  // words said by themselves wait this long for the next cast (0: they must come with it)
		// how the words used are shown
		int   showWhere = 2;  // 0 off, 1 notification, 2 subtitle
		int   showFont = 2;   // kFonts
		int   showColor = 0xE8B040;
		int   showSize = 24;
		float showSeconds = 3.0f;
	};

	constexpr const char* kFontNames = "Normal|Bold|Dragon script|Daedric script|Falmer script|Dwemer script|Mage script|Handwritten|Book";
	constexpr const char* kFonts[] = { "$EverywhereFont", "$EverywhereBoldFont", "$DragonFont", "$DaedricFont", "$FalmerFont", "$DwemerFont", "$MageScriptFont", "$HandwrittenFont", "$SkyrimBooks" };

	Config g_config;
	Config g_shipped;         // the shipped file and dropped-in files, as every character starts
	bool   g_edited = false;  // this character changed something: kept in the save
	int    g_usedThisFight = 0;
	int    g_selected = 0;

	Modifier modifier_from(const nlohmann::json& item)
	{
		Modifier m;
		m.id = item.value("id", "");
		m.words = item.value("words", "");
		m.enabled = item.value("enabled", true);
		m.magnitude = item.value("magnitude", 1.0f);
		m.duration = item.value("duration", 1.0f);
		m.area = item.value("area", 1.0f);
		m.range = item.value("range", 1.0f);
		m.cost = item.value("cost", 1.0f);
		m.experience = item.value("experience", 1.0f);
		m.burstSeconds = item.value("burstSeconds", 1.0f);
		m.count = (std::max)(item.value("count", 1), 1);
		m.minSkill = item.value("minSkill", 0);
		m.dualCast = item.value("dualCast", false);
		m.access.read(item);
		return m;
	}

	Config parse(const nlohmann::json& doc)
	{
		Config config;
		{
			config.wordsAfterIncantation = doc.value("wordsAfterIncantation", config.wordsAfterIncantation);
			config.holdSeconds = doc.value("holdSeconds", config.holdSeconds);
			config.repeatsStack = doc.value("repeatsStack", config.repeatsStack);
			config.maxPerCast = doc.value("maxPerCast", config.maxPerCast);
			config.combatLimit = doc.value("combatLimit", config.combatLimit);
			config.overLimitCancels = doc.value("overLimitCancels", config.overLimitCancels);
			config.overLimitReason = doc.value("overLimitReason", config.overLimitReason);
			config.unmetSkillCancels = doc.value("unmetSkillCancels", config.unmetSkillCancels);
			config.unmetSkillReason = doc.value("unmetSkillReason", config.unmetSkillReason);
			if (const auto show = doc.find("show"); show != doc.end() && show->is_object()) {
				config.showWhere = std::clamp(show->value("where", config.showWhere), 0, 2);
				config.showFont = std::clamp(show->value("font", config.showFont), 0, static_cast<int>(std::size(kFonts)) - 1);
				config.showColor = show->value("color", config.showColor) & 0xFFFFFF;
				config.showSize = std::clamp(show->value("size", config.showSize), 8, 72);
				config.showSeconds = show->value("seconds", config.showSeconds);
			}
			for (const auto& item : doc.value("modifiers", nlohmann::json::array())) {
				auto m = modifier_from(item);
				if (!m.id.empty() && !m.words.empty()) {
					config.modifiers.push_back(std::move(m));
				}
			}
		}
		return config;
	}

	// the shipped file, then every dropped-in file's words (an id already taken is skipped)
	Config read_shipped()
	{
		Config config;
		try {
			std::ifstream in(kConfigPath);
			if (in) {
				config = parse(nlohmann::json::parse(in, nullptr, true, true));  // comments allowed
			} else {
				logs::warn("{} is missing; only dropped-in words", kConfigPath);
			}
		} catch (const std::exception& e) {
			logs::error("{} is not valid JSON: {}", kConfigPath, e.what());
		}
		for (const auto& item : dropped_in(kDropFolder, "modifiers")) {
			auto m = modifier_from(item);
			if (m.id.empty() || m.words.empty() || std::ranges::any_of(config.modifiers, [&](const Modifier& o) { return o.id == m.id; })) {
				continue;
			}
			config.modifiers.push_back(std::move(m));
		}
		return config;
	}

	json to_json(const Config& a_config)
	{
		json doc;
		doc["about"] = "Voice Casting - Metamagic, as one character set it in game. Numbers are multipliers (1 = no change). Form keys are \"Plugin.esp|0x012FCD\".";
		doc["wordsAfterIncantation"] = a_config.wordsAfterIncantation;
		doc["holdSeconds"] = a_config.holdSeconds;
		doc["repeatsStack"] = a_config.repeatsStack;
		doc["maxPerCast"] = a_config.maxPerCast;
		doc["combatLimit"] = a_config.combatLimit;
		doc["overLimitCancels"] = a_config.overLimitCancels;
		doc["overLimitReason"] = a_config.overLimitReason;
		doc["unmetSkillCancels"] = a_config.unmetSkillCancels;
		doc["unmetSkillReason"] = a_config.unmetSkillReason;
		doc["show"] = { { "where", a_config.showWhere }, { "font", a_config.showFont }, { "color", a_config.showColor }, { "size", a_config.showSize }, { "seconds", a_config.showSeconds } };
		auto& list = doc["modifiers"] = json::array();
		for (const auto& m : a_config.modifiers) {
			json item;
			item["id"] = m.id;
			item["words"] = m.words;
			item["enabled"] = m.enabled;
			item["magnitude"] = m.magnitude;
			item["duration"] = m.duration;
			item["area"] = m.area;
			item["range"] = m.range;
			item["cost"] = m.cost;
			item["experience"] = m.experience;
			item["burstSeconds"] = m.burstSeconds;
			item["count"] = m.count;
			item["minSkill"] = m.minSkill;
			item["dualCast"] = m.dualCast;
			m.access.write(item);
			list.push_back(std::move(item));
		}
		return doc;
	}

	// a change made on the settings page: this character's own from now on, kept in the save
	void save_config()
	{
		g_edited = true;
	}

	std::string upper(std::string a_text)
	{
		std::ranges::transform(a_text, a_text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		return a_text;
	}

	// the words used, on screen, in the player's script and colour; a_tail follows them in the
	// plain font ("..." while the spell is still to come)
	void show_words(const std::vector<const Modifier*>& a_used, const std::string& a_tail = {})
	{
		if (g_config.showWhere == 0 || a_used.empty()) {
			return;
		}
		std::string words;
		for (const auto* m : a_used) {
			words += (words.empty() ? "" : "   ") + upper(m->words);
		}
		auto html = std::format("<font face='{}' color='#{:06X}' size='{}'>{}</font>", kFonts[g_config.showFont], g_config.showColor, g_config.showSize, words);
		if (!a_tail.empty()) {
			html += std::format("<font color='#{:06X}' size='{}'>{}</font>", g_config.showColor, g_config.showSize, a_tail);
		}
		api->Show(html.c_str(), g_config.showWhere == 2 ? "subtitle" : "notification", g_config.showSeconds);
	}

	void cancel(Context* a_context, const std::string& a_reason)
	{
		api->SetInt(a_context, Value::kCancel, 1);
		api->SetString(a_context, Value::kReason, a_reason.c_str());
	}

	// the player's skill in the spell's school
	float skill_for(RE::SpellItem* a_spell)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* item = a_spell ? a_spell->GetCostliestEffectItem() : nullptr;
		auto* effect = item ? item->baseEffect : nullptr;
		if (!player || !effect || effect->GetMagickSkill() == RE::ActorValue::kNone) {
			return 0.0f;
		}
		return player->AsActorValueOwner()->GetActorValue(effect->GetMagickSkill());
	}

	// 0.14.0: the spell's school's Dual Casting perk (Skyrim.esm), when the player has it
	bool has_dual_perk(RE::SpellItem* a_spell)
	{
		auto* player = RE::PlayerCharacter::GetSingleton();
		auto* item = a_spell ? a_spell->GetCostliestEffectItem() : nullptr;
		auto* effect = item ? item->baseEffect : nullptr;
		if (!player || !effect) {
			return false;
		}
		RE::FormID id = 0;
		switch (effect->GetMagickSkill()) {
		case RE::ActorValue::kAlteration: id = 0x153CD; break;
		case RE::ActorValue::kConjuration: id = 0x153CE; break;
		case RE::ActorValue::kDestruction: id = 0x153CF; break;
		case RE::ActorValue::kIllusion: id = 0x153D0; break;
		case RE::ActorValue::kRestoration: id = 0x153D1; break;
		default: return false;
		}
		auto* perk = RE::TESForm::LookupByID<RE::BGSPerk>(id);
		return perk && player->HasPerk(perk);
	}

	float game_float(const char* a_name, float a_fallback)
	{
		auto* settings = RE::GameSettingCollection::GetSingleton();
		auto* setting = settings ? settings->GetSetting(a_name) : nullptr;
		return setting ? setting->GetFloat() : a_fallback;
	}

	// 0.14.0: a failed cast (spell runes) is measured: our words made it harder and costlier
	void mishap_measure(Context* a_context, void*)
	{
		const auto ids = text(a_context, Value::kModifiers);
		float      magicka = 0.0f, difficulty = 0.0f;
		api->GetFloat(a_context, "magicka", &magicka);
		api->GetFloat(a_context, "difficulty", &difficulty);
		std::size_t start = 0;
		while (start < ids.size()) {
			auto end = ids.find(',', start);
			end = end == std::string::npos ? ids.size() : end;
			const auto id = ids.substr(start, end - start);
			start = end + 1;
			const auto it = std::ranges::find_if(g_config.modifiers, [&](const Modifier& m) { return m.id == id && m.enabled; });
			if (it == g_config.modifiers.end()) {
				continue;
			}
			const float cost = it->dualCast ? it->cost * game_float("fMagicDualCastingCostMult", 2.8f) : it->cost;
			magicka *= cost * static_cast<float>(it->count);
			difficulty += 10.0f * (std::max)(0.0f, cost * static_cast<float>(it->count) - 1.0f) + 0.1f * static_cast<float>(it->minSkill);
		}
		api->SetFloat(a_context, "magicka", magicka);
		api->SetFloat(a_context, "difficulty", difficulty);
	}

	void pre_cast(Context* a_context, void*)
	{
		auto*      player = RE::PlayerCharacter::GetSingleton();
		const bool fighting = player && player->IsInCombat();
		if (!fighting) {
			g_usedThisFight = 0;
		}

		// the words said that are ours and that this character may use, in order
		const auto                   heard = text(a_context, Value::kModifiers);
		std::vector<const Modifier*> said;
		std::size_t                  start = 0;
		while (start < heard.size()) {
			auto end = heard.find(',', start);
			end = end == std::string::npos ? heard.size() : end;
			const auto id = heard.substr(start, end - start);
			start = end + 1;
			const auto it = std::ranges::find_if(g_config.modifiers, [&](const Modifier& m) { return m.id == id && m.enabled; });
			if (it == g_config.modifiers.end()) {
				continue;
			}
			if (!it->access.available(it->id)) {
				api->Show(std::format("You don't know how to use \"{}\".", it->words).c_str(), "notification", 0.0f);
				continue;
			}
			if (std::ranges::find(said, &*it) == said.end() || g_config.repeatsStack) {
				said.push_back(&*it);
			}
		}
		if (g_config.maxPerCast > 0 && static_cast<int>(said.size()) > g_config.maxPerCast) {
			said.resize(g_config.maxPerCast);
		}
		if (!said.empty() && fighting && g_config.combatLimit > 0 && g_usedThisFight >= g_config.combatLimit) {
			if (g_config.overLimitCancels) {
				cancel(a_context, g_config.overLimitReason);
				return;
			}
			said.clear();  // the spell is cast without the spoken words
		}
		const bool spoken = !said.empty();

		// the words an item worn or carried, or a perk, adds by itself: once each, outside the limits
		auto used = said;
		for (const auto& m : g_config.modifiers) {
			if (m.enabled && m.access.any_automatic() && m.access.automatic()) {
				used.push_back(&m);
			}
		}
		if (used.empty()) {
			return;
		}

		RE::TESForm* form = nullptr;
		api->GetForm(a_context, Value::kSpell, &form);
		const float                  skill = skill_for(form ? form->As<RE::SpellItem>() : nullptr);
		std::vector<const Modifier*> applied;
		for (const auto* m : used) {
			if (m->minSkill > 0 && skill < static_cast<float>(m->minSkill)) {
				if (g_config.unmetSkillCancels) {
					cancel(a_context, g_config.unmetSkillReason);
					return;
				}
				continue;
			}
			if (m->dualCast) {
				// 0.14.0: dual casting, as the game does it: needs the school's Dual Casting perk
				if (!has_dual_perk(form ? form->As<RE::SpellItem>() : nullptr)) {
					if (g_config.unmetSkillCancels) {
						cancel(a_context, "you can't dual cast this school's spells");
						return;
					}
					api->Show(std::format("\"{}\": you need this school's Dual Casting perk.", m->words).c_str(), "notification", 0.0f);
					continue;
				}
				const float power = game_float("fMagicDualCastingEffectivenessBase", 2.2f);
				scale(a_context, Value::kMagnitude, power);
				scale(a_context, Value::kDuration, power);
				scale(a_context, Value::kCost, game_float("fMagicDualCastingCostMult", 2.8f));
			}
			scale(a_context, Value::kMagnitude, m->magnitude);
			scale(a_context, Value::kDuration, m->duration);
			scale(a_context, Value::kArea, m->area);
			scale(a_context, Value::kRange, m->range);
			scale(a_context, Value::kCost, m->cost);
			scale(a_context, Value::kExperience, m->experience);
			scale(a_context, Value::kBurstSeconds, m->burstSeconds);
			if (m->count > 1) {
				std::int32_t count = 1;
				api->GetInt(a_context, Value::kCount, &count);
				api->SetInt(a_context, Value::kCount, count * m->count);
			}
			applied.push_back(m);
		}
		show_words(applied);
		// for the post-cast hook (and anyone else): how many spoken words of ours shaped this cast
		api->SetInt(a_context, "x.metamagic.applied", static_cast<std::int32_t>(applied.size()));
		api->SetInt(a_context, "x.metamagic.spoken", spoken ? 1 : 0);
	}

	// Voice Casting heard words of ours before their spell: while the phrase is still being said,
	// or said by themselves and kept for the next cast. Shown at once, so the player sees the
	// shaping before the spell goes off.
	void on_modifiers(Context* a_context, void*)
	{
		const auto                   ids = text(a_context, Value::kModifiers);
		std::int32_t                 pending = 0;
		std::vector<const Modifier*> words;
		api->GetInt(a_context, Value::kPending, &pending);
		std::size_t start = 0;
		while (start < ids.size()) {
			auto end = ids.find(',', start);
			end = end == std::string::npos ? ids.size() : end;
			const auto id = ids.substr(start, end - start);
			start = end + 1;
			const auto it = std::ranges::find_if(g_config.modifiers, [&](const Modifier& m) { return m.id == id && m.enabled; });
			if (it != g_config.modifiers.end() && it->access.available(it->id)) {
				words.push_back(&*it);
			}
		}
		show_words(words, pending ? "  ..." : "  ~");
	}

	void post_cast(Context* a_context, void*)
	{
		std::int32_t spoken = 0, success = 0;
		api->GetInt(a_context, "x.metamagic.spoken", &spoken);
		api->GetInt(a_context, Value::kSuccess, &success);
		auto* player = RE::PlayerCharacter::GetSingleton();
		if (spoken && success && player && player->IsInCombat()) {
			++g_usedThisFight;
		}
	}

	// an item the player gained teaches the words it is a teacher of
	void on_gain(RE::TESBoundObject* a_object)
	{
		for (const auto& m : g_config.modifiers) {
			if (m.enabled && m.access.teaches(a_object) && learned.insert(m.id).second) {
				logs::info("{} teaches \"{}\"", a_object->GetName(), m.words);
				api->Show(std::format("{} teaches you a word of shaping: {}", a_object->GetName(), upper(m.words)).c_str(), "notification", 0.0f);
			}
		}
	}

	// "" when the word is listened for, else why not
	std::string listen_for(const Modifier& a_modifier)
	{
		api->UnregisterModifier(a_modifier.id.c_str());
		return a_modifier.enabled ? std::string(api->RegisterModifier(a_modifier.id.c_str(), a_modifier.words.c_str())) : std::string{};
	}

	// Makes a_config the one in use: the words Voice Casting listens for follow it.
	void apply(const Config& a_config)
	{
		for (const auto& m : g_config.modifiers) {
			api->UnregisterModifier(m.id.c_str());
		}
		g_config = a_config;
		g_selected = std::clamp(g_selected, 0, (std::max)(static_cast<int>(g_config.modifiers.size()) - 1, 0));
		int registered = 0;
		for (const auto& m : g_config.modifiers) {
			if (const auto why = listen_for(m); !why.empty()) {
				logs::warn("modifier \"{}\" (\"{}\") refused: {}", m.id, m.words, why);
			} else if (m.enabled) {
				++registered;
			}
		}
		api->SetWaitForPhraseEnd(kOwner, g_config.wordsAfterIncantation);
		if (VC_API_HAS(api, SetModifierHold)) {
			api->SetModifierHold(kOwner, g_config.holdSeconds);
		}
		logs::info("{} words listened for{}", registered, g_config.wordsAfterIncantation ? "; casts wait for words after the incantation" : "");
	}

	// ---- the settings page (Voice Casting's MCM, Add-ons) ----

	constexpr auto kMultiplier = "0,20,0.05,{2}x";

	void build_page(Context* a_page)
	{
		const auto& c = g_config;
		option(a_page, "header", "", "Your words (select one to edit it)");
		for (std::size_t i = 0; i < c.modifiers.size() && i < 40; ++i) {
			const auto& m = c.modifiers[i];
			std::string state = !m.enabled ? "off" : m.access.state(m.id);
			if (static_cast<int>(i) == g_selected) {
				state = state.empty() ? "editing" : state + ", editing";
			}
			option(a_page, "text", std::format("w.{}", i), m.words, state, "", "Select to edit this word on the right.");
		}
		option(a_page, "input", "add", "Add a word", "", "",
			"Type a new word (or a few). Ordinary words only: not an incantation syllable like \"ka\", and not stop, cease, enough or release.");

		option(a_page, "header", "", "When words count");
		option(a_page, "toggle", "r.after", "Words may come after the incantation", c.wordsAfterIncantation ? "1" : "0", "",
			"Off: say the words before the incantation (\"magna ka zuka\"), and casts stay instant. On: after it counts too, but every voice cast waits about a quarter second for them.");
		slider(a_page, "r.hold", "Words said alone wait for a spell", c.holdSeconds, "0,30,0.5,{1} s",
			"Say the words by themselves (\"magna\"), then the spell: they wait this long for it. 0: words only count in the same breath as the spell.");
		option(a_page, "toggle", "r.repeat", "Saying a word twice stacks it", c.repeatsStack ? "1" : "0", "", "\"magna magna\" applies magna twice.");
		slider(a_page, "r.max", "Most words in one cast", c.maxPerCast, "0,10,1,{0}", "0: no limit. Words past the limit are ignored.");
		slider(a_page, "r.fight", "Strengthened casts per fight", c.combatLimit, "0,50,1,{0}", "0: no limit. Words that apply by themselves (items, perks) don't count.");
		option(a_page, "toggle", "r.cancel", "Past the fight limit, the spell fails", c.overLimitCancels ? "1" : "0", "", "Off: past the per-fight limit the spell is cast plain.");

		option(a_page, "header", "", "Showing the words on screen");
		option(a_page, "menu", "d.where", "Show the words I used", c.showWhere == 0 ? "Off" : c.showWhere == 1 ? "Corner message" : "Subtitle line", "Off|Corner message|Subtitle line",
			"When a cast is strengthened, its words appear on screen: with the corner messages, or on the subtitle line.");
		{
			std::string all = kFontNames, current;
			std::size_t at = 0;
			for (int i = 0; at <= all.size(); ++i) {
				auto end = all.find('|', at);
				end = end == std::string::npos ? all.size() : end;
				if (i == c.showFont) {
					current = all.substr(at, end - at);
				}
				at = end + 1;
			}
			option(a_page, "menu", "d.font", "Lettering", current, kFontNames, "Dragon and Daedric are the game's own alphabets: the words become their runes.");
		}
		option(a_page, "color", "d.color", "Colour", std::to_string(c.showColor), "", "The colour of the words.");
		slider(a_page, "d.size", "Text size", c.showSize, "8,72,1,{0}", "The size of the words.");
		slider(a_page, "d.seconds", "Time on the subtitle line", c.showSeconds, "1,15,0.5,{1} s");
		option(a_page, "button", "d.test", "Preview", "", "", "Shows \"MAGNA VASTA\" as your settings would. Close the menu to see it.");

		option(a_page, "header", "", "This character");
		option(a_page, "button", "reset", "Use the mod's settings again", g_edited ? "changed here" : "as shipped",
			"Throw away every change made here for this character and use the mod's settings (with the words other mods added)?",
			"Changes made here are kept in your save, for this character only; the mod's files are never changed.");

		option(a_page, "column", "", "");
		if (g_selected < 0 || g_selected >= static_cast<int>(c.modifiers.size())) {
			option(a_page, "header", "", "No word selected");
			return;
		}
		const auto& m = c.modifiers[g_selected];
		option(a_page, "header", "", "Editing \"" + m.words + "\"");
		option(a_page, "input", "e.words", "What you say", m.words, "", "The word (or words) you say with an incantation.");
		option(a_page, "toggle", "e.enabled", "Listened for", m.enabled ? "1" : "0", "", "Off: Voice Casting ignores this word.");

		option(a_page, "header", "", "What it does (1x = unchanged)");
		slider(a_page, "e.magnitude", "Strength", m.magnitude, kMultiplier, "Each effect's magnitude: damage, healing, armour.");
		slider(a_page, "e.duration", "Duration", m.duration, kMultiplier, "How long effects last. For concentration spells see Burst length.");
		slider(a_page, "e.area", "Area", m.area, kMultiplier, "Area of effect, for spells that have one.");
		slider(a_page, "e.range", "Range", m.range, kMultiplier, "How far projectiles fly (experimental).");
		slider(a_page, "e.burst", "Burst length", m.burstSeconds, kMultiplier, "How long a voice-cast concentration spell runs.");
		slider(a_page, "e.cost", "Magicka cost", m.cost, kMultiplier, "Below 1 makes the cast cheaper.");
		slider(a_page, "e.experience", "Skill experience", m.experience, kMultiplier, "Experience the cast gives in its school.");
		slider(a_page, "e.count", "Times cast", m.count, "1,10,1,{0}", "The spell is cast this many times, each paid for.");
		slider(a_page, "e.skill", "Skill needed", m.minSkill, "0,100,5,{0}", "Your skill in the spell's school. 0: none.");
		option(a_page, "toggle", "e.dual", "Dual cast", m.dualCast ? "1" : "0", "",
			"A dual cast, as with both hands: the game's dual-casting strength and cost on top of the numbers above. Needs the Dual Casting perk of the spell's school.");
		access_rows(a_page, m.access, m.id, "word");
		option(a_page, "empty", "", "");
		option(a_page, "button", "e.remove", "Delete this word", "", "Delete \"" + m.words + "\" for this character?");
	}

	void change_page(Context* a_page)
	{
		const auto id = text(a_page, "option");
		const auto value = text(a_page, "value");
		const auto number = std::strtof(value.c_str(), nullptr);
		const bool on = value == "1";
		auto&      c = g_config;
		Modifier*  m = g_selected >= 0 && g_selected < static_cast<int>(c.modifiers.size()) ? &c.modifiers[g_selected] : nullptr;

		if (id == "d.where") {
			c.showWhere = std::clamp(static_cast<int>(number), 0, 2);
		} else if (id == "d.font") {
			c.showFont = std::clamp(static_cast<int>(number), 0, static_cast<int>(std::size(kFonts)) - 1);
		} else if (id == "d.color") {
			c.showColor = static_cast<int>(std::strtol(value.c_str(), nullptr, 10)) & 0xFFFFFF;
		} else if (id == "d.size") {
			c.showSize = static_cast<int>(number);
		} else if (id == "d.seconds") {
			c.showSeconds = number;
		} else if (id == "d.test") {
			const Modifier a{ "", "magna" }, b{ "", "vasta" };
			const auto     was = c.showWhere;
			c.showWhere = was == 0 ? 1 : was;
			show_words({ &a, &b });
			c.showWhere = was;
			api->SetString(a_page, "message", "Shown. Close the menu to see it.");
		} else if (id == "reset") {
			apply(g_shipped);
			g_edited = false;
			api->SetString(a_page, "message", "This character uses the mod's settings again.");
			return;
		} else if (id == "r.hold") {
			c.holdSeconds = number;
			if (VC_API_HAS(api, SetModifierHold)) {
				api->SetModifierHold(kOwner, number);
			}
		} else if (id == "r.after") {
			c.wordsAfterIncantation = on;
			api->SetWaitForPhraseEnd(kOwner, on);
		} else if (id == "r.repeat") {
			c.repeatsStack = on;
		} else if (id == "r.max") {
			c.maxPerCast = static_cast<int>(number);
		} else if (id == "r.fight") {
			c.combatLimit = static_cast<int>(number);
		} else if (id == "r.cancel") {
			c.overLimitCancels = on;
		} else if (id.starts_with("w.")) {
			g_selected = std::atoi(id.c_str() + 2);
		} else if (id == "add") {
			Modifier fresh;
			fresh.words = value;
			for (const unsigned char ch : value) {
				if (std::isalpha(ch)) {
					fresh.id += static_cast<char>(std::tolower(ch));
				}
			}
			while (!fresh.id.empty() && std::ranges::any_of(c.modifiers, [&](const Modifier& o) { return o.id == fresh.id; })) {
				fresh.id += "x";
			}
			const std::string why = fresh.id.empty() ? "type a word" : api->RegisterModifier(fresh.id.c_str(), fresh.words.c_str());
			if (!why.empty()) {
				api->SetString(a_page, "message", ("That word can't be used: " + why + ".").c_str());
				return;
			}
			c.modifiers.push_back(std::move(fresh));
			g_selected = static_cast<int>(c.modifiers.size()) - 1;
		} else if (!m) {
			return;
		} else if (id == "e.words") {
			const auto old = m->words;
			m->words = value;
			if (const auto why = listen_for(*m); !why.empty()) {
				m->words = old;
				listen_for(*m);
				api->SetString(a_page, "message", ("That word can't be used: " + why + ".").c_str());
				return;
			}
		} else if (id == "e.enabled") {
			m->enabled = on;
			listen_for(*m);
		} else if (id == "e.magnitude") {
			m->magnitude = number;
		} else if (id == "e.duration") {
			m->duration = number;
		} else if (id == "e.area") {
			m->area = number;
		} else if (id == "e.range") {
			m->range = number;
		} else if (id == "e.cost") {
			m->cost = number;
		} else if (id == "e.experience") {
			m->experience = number;
		} else if (id == "e.burst") {
			m->burstSeconds = number;
		} else if (id == "e.count") {
			m->count = (std::max)(static_cast<int>(number), 1);
		} else if (id == "e.skill") {
			m->minSkill = static_cast<int>(number);
		} else if (id == "e.dual") {
			m->dualCast = value == "1";
		} else if (id == "e.remove") {
			api->UnregisterModifier(m->id.c_str());
			learned.erase(m->id);
			c.modifiers.erase(c.modifiers.begin() + g_selected);
			g_selected = (std::max)(g_selected - 1, 0);
		} else if (access_change(m->access, m->id, id, value)) {
			scan_inventory();  // a teacher just chosen may already be carried
		}
		save_config();
	}

	void menu(Context* a_page, void*)
	{
		if (text(a_page, "action") == "build") {
			build_page(a_page);
		} else {
			change_page(a_page);
		}
	}

	void on_message(SKSE::MessagingInterface::Message* a_message)
	{
		if (a_message->type == SKSE::MessagingInterface::kPostPostLoad) {
			if (!find_api()) {
				return;
			}
			g_shipped = read_shipped();
			apply(g_shipped);
			api->AddHook(Event::kPreCast, pre_cast, nullptr, 0);
			api->AddHook(Event::kPostCast, post_cast, nullptr, 0);
			api->AddHook(Event::kModifiers, on_modifiers, nullptr, 0);  // refused by DLLs before 0.10.0: no early display there
			api->AddHook(Event::kMishapMeasure, mishap_measure, nullptr, 0);  // refused before 0.14.0
			api->AddMenuPage(kOwner, "Metamagic", menu, nullptr);
		} else if (a_message->type == SKSE::MessagingInterface::kDataLoaded && api) {
			watch_gains(on_gain);
		} else if ((a_message->type == SKSE::MessagingInterface::kPostLoadGame || a_message->type == SKSE::MessagingInterface::kNewGame) && api) {
			scan_inventory();  // teachers already carried
		}
	}
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	logs::info("Voice Casting - Metamagic {} loaded", SKSE::GetPluginVersion().string());
	// this character's own settings, kept in the save
	editsToSave = [] { return g_edited ? to_json(g_config).dump() : std::string{}; };
	editsLoaded = [](const std::string& a_text) {
		if (!api) {
			return;
		}
		if (a_text.empty()) {
			if (g_edited) {
				apply(g_shipped);
			}
			g_edited = false;
			return;
		}
		try {
			apply(parse(nlohmann::json::parse(a_text)));
			g_edited = true;
		} catch (const std::exception& e) {
			logs::error("this save's Metamagic settings are unreadable ({}); using the mod's", e.what());
			apply(g_shipped);
			g_edited = false;
		}
	};
	keep_learned('VCMM');
	SKSE::GetMessagingInterface()->RegisterListener(on_message);
	return true;
}
