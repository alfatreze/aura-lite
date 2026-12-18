#pragma once
#include "services/settings/ProfileService.h"
#include "fat/AtomicFatFile.h"

// Save-transfer tests must explicitly own both players, independent of test order.
inline bool seedTransferPlayers()
{
    auto alice = aura::DefaultOwnerProfile();
    alice.uid8 = "alice002";
    alice.isOwner = false;
    alice.displayName = "Alice";
    aura::ProfilesManifest manifest;
    manifest.activeUid = "owner001";
    manifest.profiles = {aura::DefaultOwnerProfile(), alice};
    const auto json = aura::SerializeProfilesManifestJson(manifest);
    return AtomicFatFile::WriteValidated(aura::ProfilePaths::ManifestPath(),
        json.data(), static_cast<u32>(json.size()));
}
