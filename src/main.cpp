// Voice Casting - Metamagic: modifier words said with an incantation that change the cast.
// "magna ka zuka" is a stronger Sparks; "vasta longa la duza" a wider, longer Sun Fire.
//
// Words can be said, taught by items, required by perks, or applied by themselves while an item is
// worn or carried or a perk is held. The words used are shown on screen in a script and colour of
// the player's choosing. Everything is edited in game (Voice Casting's MCM, Add-ons) and kept in
// Data/SKSE/Plugins/VoiceCastingMetamagic.json.
//
// It uses only Voice Casting's public API (VoiceCastingAPI.h): RegisterModifier for the words, a
// "precast" hook that turns the words into the cast's values, AddMenuPage for its settings and
// Show for the display.

#include "VoiceCastingAddon.h"

namespace
{
	using namespace vcsub;

	constexpr auto kConfigPath = "Data/SKSE/Plugins/VoiceCastingMetamagic.json";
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
		// how the words used are shown
		int   showWhere = 1;  // 0 off, 1 notification, 2 subtitle
		int   showFont = 2;   // kFonts
		int   showColor = 0xE8B040;
		int   showSize = 24;
		float showSeconds = 3.0f;
	};

	constexpr const char* kFontNames = "Normal|Bold|Dragon script|Daedric script|Falmer script|Dwemer script|Mage script|Handwritten|Book";
	constexpr const char* kFonts[] = { "$EverywhereFont", "$EverywhereBoldFont", "$DragonFont", "$DaedricFont", "$FalmerFont", "$DwemerFont", "$MageScriptFont", "$HandwrittenFont", "$SkyrimBooks" };

	Config g_config;
	int    g_usedThisFight = 0;
	int    g_selected = 0;

	Config read_config()
	{
		Config        config;
		std::ifstream in(kConfigPath);
		if (!in) {
			logs::warn("{} is missing; no modifiers", kConfigPath);
			return config;
		}
		try {
			const auto doc = nlohmann::json::parse(in, nullptr, true, true);  // comments allowed
			config.wordsAfterIncantation = doc.value("wordsAfterIncantation", config.wordsAfterIncantation);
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
				Modifier m;
				m.id = item.value("id", "");
				m.words = item.value("words", "");
				if (m.id.empty() || m.words.empty()) {
					continue;
				}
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
				m.access.read(item);
				config.modifiers.push_back(std::move(m));
			}
		} catch (const std::exception& e) {
			logs::error("{} is not valid JSON: {}", kConfigPath, e.what());
		}
		return config;
	}

	void save_config()
	{
		json doc;
		doc["about"] = "Voice Casting - Metamagic. Edit in game: MCM, Voice Casting, Add-ons, Metamagic. Numbers are multipliers (1 = no change). Form keys are \"Plugin.esp|0x012FCD\".";
		doc["wordsAfterIncantation"] = g_config.wordsAfterIncantation;
		doc["repeatsStack"] = g_config.repeatsStack;
		doc["maxPerCast"] = g_config.maxPerCast;
		doc["combatLimit"] = g_config.combatLimit;
		doc["overLimitCancels"] = g_config.overLimitCancels;
		doc["overLimitReason"] = g_config.overLimitReason;
		doc["unmetSkillCancels"] = g_config.unmetSkillCancels;
		doc["unmetSkillReason"] = g_config.unmetSkillReason;
		doc["show"] = { { "where", g_config.showWhere }, { "font", g_config.showFont }, { "color", g_config.showColor }, { "size", g_config.showSize }, { "seconds", g_config.showSeconds } };
		auto& list = doc["modifiers"] = json::array();
		for (const auto& m : g_config.modifiers) {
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
			m.access.write(item);
			list.push_back(std::move(item));
		}
		write_json(kConfigPath, doc);
	}

	std::string upper(std::string a_text)
	{
		std::ranges::transform(a_text, a_text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		return a_text;
	}

	// the words used, on screen, in the player's script and colour
	void show_words(const std::vector<const Modifier*>& a_used)
	{
		if (g_config.showWhere == 0 || a_used.empty()) {
			return;
		}
		std::string words;
		for (const auto* m : a_used) {
			words += (words.empty() ? "" : "   ") + upper(m->words);
		}
		const auto html = std::format("<font face='{}' color='#{:06X}' size='{}'>{}</font>", kFonts[g_config.showFont], g_config.showColor, g_config.showSize, words);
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
			if (m.access.teaches(a_object) && learned.insert(m.id).second) {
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

	// ---- the settings page (Voice Casting's MCM, Add-ons) ----

	constexpr auto kMultiplier = "0,20,0.05,{2}x";

	void build_page(Context* a_page)
	{
		const auto& c = g_config;
		option(a_page, "header", "", "Showing the words");
		option(a_page, "menu", "d.where", "Show the words used", c.showWhere == 0 ? "Off" : c.showWhere == 1 ? "Notification" : "Subtitle", "Off|Notification|Subtitle",
			"When a cast is shaped, its words appear on screen: with the corner messages, or on the subtitle line.");
		{
			std::vector<std::string> names;
			std::string              all = kFontNames, current;
			std::size_t              at = 0;
			for (int i = 0; at <= all.size(); ++i) {
				auto end = all.find('|', at);
				end = end == std::string::npos ? all.size() : end;
				if (i == c.showFont) {
					current = all.substr(at, end - at);
				}
				at = end + 1;
			}
			option(a_page, "menu", "d.font", "Script", current, kFontNames, "The lettering the words are shown in. Dragon and Daedric are the game's own alphabets: the words become their runes.");
		}
		option(a_page, "color", "d.color", "Colour", std::to_string(c.showColor));
		slider(a_page, "d.size", "Size", c.showSize, "8,72,1,{0}");
		slider(a_page, "d.seconds", "Subtitle time", c.showSeconds, "1,15,0.5,{1} s", "How long the words stay on the subtitle line.");
		option(a_page, "text", "d.test", "Show an example", "", "", "Shows \"MAGNA VASTA\" as your settings would.");

		option(a_page, "header", "", "Rules");
		option(a_page, "toggle", "r.after", "Words after the incantation", c.wordsAfterIncantation ? "1" : "0", "",
			"Off: say the words before the incantation, and casts stay instant. On: words after it count too, and every voice cast waits about a quarter second for them.");
		option(a_page, "toggle", "r.repeat", "Repeated words stack", c.repeatsStack ? "1" : "0", "", "\"magna magna\" applies twice.");
		slider(a_page, "r.max", "Most words per cast", c.maxPerCast, "0,10,1,{0}", "0: no limit. Extra spoken words are ignored.");
		slider(a_page, "r.fight", "Shaped casts per fight", c.combatLimit, "0,50,1,{0}", "0: no limit. Words from items and perks don't count.");
		option(a_page, "toggle", "r.cancel", "Over the limit, the cast fails", c.overLimitCancels ? "1" : "0", "", "Off: over the per-fight limit the spell is cast plain.");

		option(a_page, "header", "", "Words (select one to edit it)");
		for (std::size_t i = 0; i < c.modifiers.size() && i < 40; ++i) {
			const auto& m = c.modifiers[i];
			std::string state = !m.enabled ? "off" : !m.access.available(m.id) ? "not known" : m.access.any_automatic() ? "automatic" : "";
			if (static_cast<int>(i) == g_selected) {
				state = state.empty() ? "<" : state + " <";
			}
			option(a_page, "text", std::format("w.{}", i), m.words, state, "", "Select to edit this word in the right column.");
		}
		option(a_page, "input", "add", "Add a word", "", "", "Type a new word (or a few). Ordinary words only: not an incantation syllable like \"ka\", and not stop, cease, enough or release.");

		option(a_page, "column", "", "");
		if (g_selected < 0 || g_selected >= static_cast<int>(c.modifiers.size())) {
			option(a_page, "header", "", "No word selected");
			return;
		}
		const auto& m = c.modifiers[g_selected];
		option(a_page, "header", "", "\"" + m.words + "\"");
		option(a_page, "input", "e.words", "Word", m.words, "", "What you say.");
		option(a_page, "toggle", "e.enabled", "Enabled", m.enabled ? "1" : "0");
		slider(a_page, "e.magnitude", "Strength", m.magnitude, kMultiplier, "Each effect's magnitude: damage, healing, armour.");
		slider(a_page, "e.duration", "Duration", m.duration, kMultiplier, "How long effects last. Not for concentration spells: see Burst length.");
		slider(a_page, "e.area", "Area", m.area, kMultiplier, "Area of effect, for spells that have one.");
		slider(a_page, "e.range", "Range", m.range, kMultiplier, "How far projectiles fly (experimental).");
		slider(a_page, "e.cost", "Magicka cost", m.cost, kMultiplier);
		slider(a_page, "e.experience", "Skill experience", m.experience, kMultiplier);
		slider(a_page, "e.burst", "Burst length", m.burstSeconds, kMultiplier, "A concentration spell's burst.");
		slider(a_page, "e.count", "Casts", m.count, "1,10,1,{0}", "The spell is cast this many times, each charged.");
		slider(a_page, "e.skill", "Skill needed", m.minSkill, "0,100,5,{0}", "Your skill in the spell's school. 0: none.");
		access_rows(a_page, m.access, m.id, "word");
		option(a_page, "empty", "", "");
		option(a_page, "text", "e.remove", "Remove this word", "");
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
			api->SetString(a_page, "message", "Close the menu to see it.");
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
			g_config = read_config();
			int registered = 0;
			for (const auto& m : g_config.modifiers) {
				if (const auto why = listen_for(m); !why.empty()) {
					logs::warn("modifier \"{}\" (\"{}\") refused: {}", m.id, m.words, why);
				} else if (m.enabled) {
					++registered;
				}
			}
			api->AddHook(Event::kPreCast, pre_cast, nullptr, 0);
			api->AddHook(Event::kPostCast, post_cast, nullptr, 0);
			api->AddMenuPage(kOwner, "Metamagic", menu, nullptr);
			if (g_config.wordsAfterIncantation) {
				api->SetWaitForPhraseEnd(kOwner, true);
			}
			logs::info("{} words listened for{}", registered, g_config.wordsAfterIncantation ? "; casts wait for words after the incantation" : "");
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
	keep_learned('VCMM');
	SKSE::GetMessagingInterface()->RegisterListener(on_message);
	return true;
}
