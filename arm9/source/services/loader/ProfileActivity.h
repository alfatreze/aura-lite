#pragma once
#include "services/settings/AppSettings.h"
#include <string>
#include <vector>

// Dates are device-local. The shared playtime document has counts/minutes only.
struct ProfileActivityRow {
    std::string id;
    std::string title;
    u32 playCount = 0;
    u32 playMinutes = 0;
    u16 firstPlayedDate = 0;
    u16 lastPlayedDate = 0;
    u32 pathHash = 0;
};
struct ProfileActivity {
    std::vector<ProfileActivityRow> games;
    std::vector<DailyPlayEntry> days;
};

bool LoadProfileActivity(const char* uid, ProfileActivity& out);
bool AddProfileMinutes(const char* uid, const std::string& id, u32 previous, u32 extra);
bool RecordProfileLaunch(const char* uid, const char* gameCode, const char* path, u16 today);
void ApplyProfilePlayCounts(const ProfileActivity& activity, AppSettings& settings);
