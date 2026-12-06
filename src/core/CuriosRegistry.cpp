#include "core/CuriosRegistry.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <thread>

namespace levicurios::core {

namespace {

thread_local std::uint32_t tCallbackDepth = 0;

std::string normalizeKey(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (unsigned char ch : raw) {
        if (std::isalnum(ch) || ch == '_' || ch == '-' || ch == ':') {
            out.push_back(static_cast<char>(std::tolower(ch)));
        }
    }
    return out;
}

} // namespace

CuriosRegistry::CallbackScope::CallbackScope(CuriosRegistry& reg) noexcept : mReg(reg) {
    ++tCallbackDepth;
    mReg.mInFlightCallbacks.fetch_add(1, std::memory_order_acq_rel);
}

CuriosRegistry::CallbackScope::~CallbackScope() noexcept {
    mReg.mInFlightCallbacks.fetch_sub(1, std::memory_order_acq_rel);
    if (tCallbackDepth > 0) --tCallbackDepth;
}

SlotTypeMeta CuriosRegistry::builtinMeta(std::string_view slotType) {
    struct Entry {
        std::string_view id;
        std::string_view ja;
        std::string_view en;
        std::int32_t     order;
    };
    static constexpr Entry kBuiltins[] = {
        {"head",     "頭",     "Head",     10 },
        {"necklace", "首",     "Necklace", 20 },
        {"back",     "背中",   "Back",     30 },
        {"body",     "体",     "Body",     40 },
        {"belt",     "腰",     "Belt",     50 },
        {"hands",    "手",     "Hands",    60 },
        {"ring",     "指輪",   "Ring",     70 },
        {"feet",     "足",     "Feet",     80 },
        {"charm",    "お守り", "Charm",    90 },
        {"curio",    "装飾",   "Curio",    100},
    };
    for (auto const& e : kBuiltins) {
        if (e.id == slotType) {
            return SlotTypeMeta{std::string(e.id), std::string(e.ja), std::string(e.en), 0, e.order};
        }
    }
    std::string fallback(slotType);
    return SlotTypeMeta{fallback, fallback, fallback, 0, 200};
}

bool CuriosRegistry::requestSlotType(std::string const& modName, SlotRequestEntry req) {
    if (modName.empty()) return false;
    req.slotType = normalizeKey(req.slotType);
    if (req.slotType.empty()) return false;
    req.minCount = std::min<std::uint32_t>(req.minCount, 32);

    std::lock_guard lock(mMutex);
    mSlotRequests[modName][req.slotType] = std::move(req);
    return true;
}

bool CuriosRegistry::registerItem(RegisteredItem item) {
    if (item.modName.empty() || item.itemId.empty()) return false;
    std::vector<std::string> cleanedSlots;
    cleanedSlots.reserve(item.compatibleSlots.size());
    for (auto const& s : item.compatibleSlots) {
        auto norm = normalizeKey(s);
        if (!norm.empty() && std::find(cleanedSlots.begin(), cleanedSlots.end(), norm) == cleanedSlots.end()) {
            cleanedSlots.push_back(std::move(norm));
        }
    }
    if (cleanedSlots.empty()) return false;
    item.compatibleSlots = std::move(cleanedSlots);
    if (item.displayName.empty()) item.displayName = item.itemId;
    if (item.displayNameEn.empty()) item.displayNameEn = item.displayName;

    std::lock_guard lock(mMutex);
    mItems[item.itemId] = std::move(item);
    return true;
}

void CuriosRegistry::unregisterMod(std::string_view modName) {
    {
        std::lock_guard lock(mMutex);
        mSlotRequests.erase(std::string(modName));
        for (auto it = mItems.begin(); it != mItems.end();) {
            if (it->second.modName == modName) {
                it = mItems.erase(it);
            } else {
                ++it;
            }
        }
    }
    // Wait until any in-flight callbacks on other threads finish before the caller unloads its code/data.
    while (mInFlightCallbacks.load(std::memory_order_acquire) > tCallbackDepth) {
        std::this_thread::yield();
    }
}

void CuriosRegistry::clear() {
    {
        std::lock_guard lock(mMutex);
        mSlotRequests.clear();
        mItems.clear();
    }
    while (mInFlightCallbacks.load(std::memory_order_acquire) > tCallbackDepth) {
        std::this_thread::yield();
    }
}

std::vector<SlotTypeMeta> CuriosRegistry::resolveSlotTypes(CuriosConfig const& cfg) const {
    std::unordered_map<std::string, SlotTypeMeta> merged;
    {
        std::lock_guard lock(mMutex);
        for (auto const& [mod, reqMap] : mSlotRequests) {
            for (auto const& [slotType, req] : reqMap) {
                auto it = merged.find(slotType);
                if (it == merged.end()) {
                    auto meta = builtinMeta(slotType);
                    if (!req.labelJa.empty()) meta.labelJa = req.labelJa;
                    if (!req.labelEn.empty()) meta.labelEn = req.labelEn;
                    if (req.sortOrder != 0) meta.sortOrder = std::min(meta.sortOrder, req.sortOrder);
                    meta.count = req.minCount;
                    merged.emplace(slotType, std::move(meta));
                } else {
                    it->second.count = std::max(it->second.count, req.minCount);
                    if (it->second.labelJa == it->second.slotType && !req.labelJa.empty()) {
                        it->second.labelJa = req.labelJa;
                    }
                    if (it->second.labelEn == it->second.slotType && !req.labelEn.empty()) {
                        it->second.labelEn = req.labelEn;
                    }
                    if (req.sortOrder != 0) {
                        it->second.sortOrder = std::min(it->second.sortOrder, req.sortOrder);
                    }
                }
            }
        }
    }

    for (auto const& [slotType, overrideCount] : cfg.slotOverrides) {
        auto norm = normalizeKey(slotType);
        if (norm.empty()) continue;
        auto it = merged.find(norm);
        if (it == merged.end()) {
            auto meta  = builtinMeta(norm);
            meta.count = overrideCount;
            merged.emplace(std::move(norm), std::move(meta));
        } else {
            it->second.count = overrideCount;
        }
    }

    std::vector<SlotTypeMeta> out;
    out.reserve(merged.size());
    for (auto& [k, v] : merged) {
        if (v.count > 0) {
            out.push_back(std::move(v));
        }
    }
    std::sort(out.begin(), out.end(), [](SlotTypeMeta const& a, SlotTypeMeta const& b) {
        if (a.sortOrder != b.sortOrder) return a.sortOrder < b.sortOrder;
        return a.slotType < b.slotType;
    });
    return out;
}

std::vector<ActiveSlotDescriptor> CuriosRegistry::resolveActiveSlots(CuriosConfig const& cfg) const {
    auto types = resolveSlotTypes(cfg);
    std::vector<ActiveSlotDescriptor> out;
    for (auto const& t : types) {
        for (std::uint32_t i = 0; i < t.count; ++i) {
            ActiveSlotDescriptor d;
            d.slotType = t.slotType;
            d.index    = i;
            d.slotKey  = makeSlotKey(t.slotType, i);
            if (t.count > 1) {
                d.labelJa = t.labelJa + " " + std::to_string(i + 1);
                d.labelEn = t.labelEn + " " + std::to_string(i + 1);
            } else {
                d.labelJa = t.labelJa;
                d.labelEn = t.labelEn;
            }
            out.push_back(std::move(d));
        }
    }
    return out;
}

std::uint32_t CuriosRegistry::getSlotCount(std::string_view slotType, CuriosConfig const& cfg) const {
    auto norm = normalizeKey(slotType);
    if (norm.empty()) return 0;
    if (auto it = cfg.slotOverrides.find(norm); it != cfg.slotOverrides.end()) {
        return it->second;
    }
    std::uint32_t maxCount = 0;
    std::lock_guard lock(mMutex);
    for (auto const& [mod, reqMap] : mSlotRequests) {
        if (auto it = reqMap.find(norm); it != reqMap.end()) {
            maxCount = std::max(maxCount, it->second.minCount);
        }
    }
    return maxCount;
}

std::optional<RegisteredItem> CuriosRegistry::findItem(std::string_view itemId) const {
    std::lock_guard lock(mMutex);
    auto it = mItems.find(std::string(itemId));
    if (it == mItems.end()) return std::nullopt;
    return it->second;
}

bool CuriosRegistry::isItemRegistered(std::string_view itemId) const {
    std::lock_guard lock(mMutex);
    return mItems.find(std::string(itemId)) != mItems.end();
}

bool CuriosRegistry::canItemEquipInSlot(
    std::string_view    itemId,
    std::string_view    slotType,
    std::uint32_t       index,
    CuriosConfig const& cfg
) const {
    auto item = findItem(itemId);
    if (!item) return false;
    auto norm = normalizeKey(slotType);
    if (index >= getSlotCount(norm, cfg)) return false;
    return std::find(item->compatibleSlots.begin(), item->compatibleSlots.end(), norm) != item->compatibleSlots.end();
}

std::vector<RegisteredItem> CuriosRegistry::allItemsSnapshot() const {
    std::lock_guard lock(mMutex);
    std::vector<RegisteredItem> out;
    out.reserve(mItems.size());
    for (auto const& [k, v] : mItems) {
        out.push_back(v);
    }
    return out;
}

std::size_t CuriosRegistry::registeredItemCount() const {
    std::lock_guard lock(mMutex);
    return mItems.size();
}

std::size_t CuriosRegistry::registeredModCount() const {
    std::lock_guard lock(mMutex);
    std::unordered_map<std::string, bool> mods;
    for (auto const& [m, _] : mSlotRequests) mods[m] = true;
    for (auto const& [_, item] : mItems) mods[item.modName] = true;
    return mods.size();
}

std::string CuriosRegistry::makeSlotKey(std::string_view slotType, std::uint32_t index) {
    return std::string(slotType) + ":" + std::to_string(index);
}

std::optional<std::pair<std::string, std::uint32_t>> CuriosRegistry::parseSlotKey(std::string_view raw) {
    if (raw.empty()) return std::nullopt;

    // Support "slotType:index" (canonical), "slotType_index" (legacy/CLI convenience), and "slotType" (index=0).
    auto parseTrailingIndex = [](std::string_view s, char sep) -> std::optional<std::pair<std::string, std::uint32_t>> {
        auto pos = s.rfind(sep);
        if (pos == std::string_view::npos || pos == 0 || pos + 1 >= s.size()) return std::nullopt;
        auto tail = s.substr(pos + 1);
        std::uint32_t idx = 0;
        auto [ptr, ec] = std::from_chars(tail.data(), tail.data() + tail.size(), idx);
        if (ec != std::errc{} || ptr != tail.data() + tail.size()) return std::nullopt;
        auto head = normalizeKey(s.substr(0, pos));
        if (head.empty()) return std::nullopt;
        return std::make_pair(std::move(head), idx);
    };

    if (auto p = parseTrailingIndex(raw, ':')) return p;
    if (auto p = parseTrailingIndex(raw, '_')) return p;

    auto norm = normalizeKey(raw);
    if (norm.empty()) return std::nullopt;
    return std::make_pair(std::move(norm), 0u);
}

} // namespace levicurios::core
