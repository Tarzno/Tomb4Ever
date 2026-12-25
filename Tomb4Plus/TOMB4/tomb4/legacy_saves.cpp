#include "../tomb4/pch.h"
#include "legacy_saves.h"
#include "save_convert.h"
#include "../specific/function_stubs.h"
#include "../specific/platform.h"
#include <string>
#include <vector>

static std::vector<std::string> old_forms;

void T4POldSaveFormsReset() {
	old_forms.clear();
}

int32_t T4POldSaveForms() {
	return (int32_t)old_forms.size();
}

void T4POldSaveForm(const char* form) {
	for (const std::string& known : old_forms) {
		if (known == form)
			return;
	}
	old_forms.push_back(form);
	Log(0, "unsupported old savegame: it holds %s. This engine no longer reads that form (log 1293); a build with "
	       "T4P_LEGACY_SAVES=1, or tomb4plus_1292c, does.", form);
}

void T4POldSaveStop() {
	const char* why = "This savegame was written by an early version of Tomb4Ever (before 21 December 2026). Its objects are stored "
	                  "in a form this version does not read any more.";
	if (T4PConvertRuns()) {
		T4PConvertStop(why);
		return;
	}
	platform_fatal_error("%s", why);
}
