#pragma once
// cloud_state.h - what the Cloud Files attributes on a listed item say about
// where its content lives. Pure attribute decoding: no I/O, so asking can never
// make a sync engine download anything.
#include <windows.h>
#include <cstdint>

namespace pulse::fs {

// Older SDKs lack some of these names; the values are fixed by the file system.
inline constexpr DWORD kAttrRecallOnOpen = 0x00040000;       // FILE_ATTRIBUTE_RECALL_ON_OPEN
inline constexpr DWORD kAttrPinned = 0x00080000;             // FILE_ATTRIBUTE_PINNED
inline constexpr DWORD kAttrUnpinned = 0x00100000;           // FILE_ATTRIBUTE_UNPINNED
inline constexpr DWORD kAttrRecallOnDataAccess = 0x00400000; // FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS

enum class CloudState : uint8_t {
    Local,  // content present, may be freed again
    Online, // placeholder: opening it downloads
    Pinned, // kept on this device
};

// Any of these: content (or, for folders, the listing) is not on this device,
// and reading it would make the sync engine download it. The one definition
// every reader (thumbnails, previews, properties, content index, folder
// thumbnails, hover preview) checks before touching file content.
inline constexpr DWORD kCloudPlaceholderAttrs = FILE_ATTRIBUTE_OFFLINE | kAttrRecallOnOpen | kAttrRecallOnDataAccess;

constexpr bool IsCloudPlaceholder(DWORD attrs) noexcept {
    return (attrs & kCloudPlaceholderAttrs) != 0;
}

constexpr CloudState CloudStateFromAttrs(DWORD attrs) noexcept {
    if (attrs & kAttrPinned) return CloudState::Pinned;
    if (IsCloudPlaceholder(attrs)) return CloudState::Online;
    return CloudState::Local;
}

// What the sync engine reports for an item (System.StorageProviderState,
// STORAGEPROVIDERSTATE_* values). Transfers and problems drive the badge; the
// sparse / in-sync / pinned values also say where the content lives, which is
// the only per-item answer for folders.
enum class CloudSync : uint8_t { Idle, Syncing, Error };

// STORAGEPROVIDERSTATE_* (propkey.h; the SDK enum does not name every value).
// Sparse / in-sync / pinned are the engine's own answer to "where does this
// item live". Folders are the reason to read it: their own attributes carry
// no recall bits even when everything below them is online-only.
inline constexpr uint32_t kProviderStateSparse = 1; // online-only
inline constexpr uint32_t kProviderStateInSync = 2; // content on this device
inline constexpr uint32_t kProviderStatePinned = 3; // always keep on this device

// Maps the provider's location states; false for transfer/error/other states.
constexpr bool CloudStateFromProviderState(uint32_t state, CloudState* out) noexcept {
    switch (state) {
    case kProviderStateSparse: *out = CloudState::Online; return true;
    case kProviderStateInSync: *out = CloudState::Local; return true;
    case kProviderStatePinned: *out = CloudState::Pinned; return true;
    default: return false;
    }
}

constexpr CloudSync CloudSyncFromProviderState(uint32_t state) noexcept {
    switch (state) {
    case 4:  // PENDING_UPLOAD
    case 5:  // PENDING_DOWNLOAD
    case 6:  // TRANSFERRING
    case 10: // PENDING_UNSPECIFIED
        return CloudSync::Syncing;
    case 7:  // ERROR
    case 8:  // WARNING
        return CloudSync::Error;
    default: // NONE, SPARSE, IN_SYNC, PINNED, EXCLUDED
        return CloudSync::Idle;
    }
}

} // namespace pulse::fs
