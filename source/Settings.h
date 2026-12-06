#pragma once

#include "Singleton.h"
#include <unordered_map>
#include <mutex>

#define SETTING_THEME_PREFIX "theme_"
#define SETTING_ACTIVE_THEME "theme"
#define SETTING_RENDERER "renderer"
#define SETTING_WINDOWS "windows"
#define SETTING_FILES "files"
#define SETTING_SHOW_LINES "showlines"
#define SETTING_SHOW_BYTES "showbytes"

#define SETTING_LAST_DIR "lastDir"                  // directory the file requestors open in

#define SETTING_UAE_KICKSTART "uae_kickstart"        // Kickstart ROM file; empty = the built-in AROS ROM
#define SETTING_UAE_MODEL "uae_model"                // UaeModel + 1 (0 = not set)
#define SETTING_UAE_VOLUME "uae_volume"              // percent + 1 (0 = not set)
#define SETTING_UAE_DF0 "uae_df0"                    // disk image in DF0 at start-up
#define SETTING_UAE_DF1 "uae_df1"                    // disk image in DF1 at start-up (also turns the drive on)
#define SETTING_UAE_DH0 "uae_dh0"                    // hard drive DH0: "hdf <image path>" or "dir <folder path>"
#define SETTING_UAE_DH1 "uae_dh1"                    // hard drive DH1, the same
#define SETTING_UAE_DF2 "uae_df2"                    // disk image in DF2 at start-up (also turns DF1 and DF2 on)
#define SETTING_UAE_SLOW_RAM "uae_slowRam"           // slow RAM at $C00000 in 256K units + 1 (0 = not set, the model's own)
#define SETTING_UAE_FAST_RAM "uae_fastRam"           // Zorro II fast RAM in MB + 1 (0 = not set, none)
#define SETTING_UAE_IS_PAL "uae_isPal"               // 1 PAL, 2 NTSC (0 = not set)

class Settings : public Singleton<Settings>
{
public:
	Settings();
	~Settings();

	void Load();
	void Save();

	bool Exists(const char* name);

	bool GetBool(const char* name);
	int GetInt(const char* name);
	float GetFloat(const char* name);
	SDL_Color GetColor(const char* name);
	std::string GetString(const char* name);
	std::vector<std::string> GetStringList(const char* name);

	void SetBool(const char* name, bool val);
	void SetInt(const char* name, int val);
	void SetFloat(const char* name, float val);
	void SetColor(const char* name, const SDL_Color &val);
	void SetString(const char* name, const std::string &val);
	void SetStringList(const char* name, const std::vector<std::string> &val);

	std::vector<std::string> GetItemsStartWith(const char *name);

private:
	struct SettingItem
	{
		SettingItem(const std::string& name) : m_name(name) {}

		std::string m_name;
		std::vector<std::string> m_tokens;
	};

	std::unordered_map<u64, SettingItem*> m_settings;
	std::mutex m_lock;

	SettingItem* Find(const char* name);
	SettingItem* FindOrCreate(const char* name);
};
