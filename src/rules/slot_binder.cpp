#include "rule_compiler.hpp"

#include <jsoncons/json.hpp>

#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace eidos {

std::unique_ptr<CompiledModel> bind_slots(
    const CompiledModel &model,
    std::string_view mapping_json) {
    if (mapping_json.empty()) {
        return nullptr;
    }
    try {
        const jsoncons::json doc = jsoncons::json::parse(mapping_json);
        if (!doc.is_object()) {
            return nullptr;
        }

        auto cloned = std::make_unique<CompiledModel>(model);
        const std::string orig_version = model.metadata.version_hash.empty()
            ? compute_model_version_hash(model)
            : model.metadata.version_hash;

        auto find_slot_index = [&](std::string_view key) -> size_t {
            std::string_view cur = key;
            for (size_t hop = 0; hop <= cloned->metadata.slot_aliases.size(); ++hop) {
                for (size_t i = 0; i < cloned->slots.size(); ++i) {
                    if (cloned->slots[i].name == cur) {
                        return i;
                    }
                }
                bool advanced = false;
                for (const auto &[orig, bound] : cloned->metadata.slot_aliases) {
                    if (orig == cur) {
                        cur = bound;
                        advanced = true;
                        break;
                    }
                }
                if (!advanced) {
                    break;
                }
            }
            return cloned->slots.size();
        };

        std::unordered_map<size_t, std::string> pending_renames;
        if (doc.contains("rename")) {
            const auto &ren = doc["rename"];
            if (!ren.is_object()) {
                return nullptr;
            }
            for (const auto &kv : ren.object_range()) {
                if (!kv.value().is_string()) {
                    return nullptr;
                }
                const std::string target = kv.value().as<std::string>();
                if (target.empty()) {
                    return nullptr;
                }
                const size_t idx = find_slot_index(kv.key());
                if (idx >= cloned->slots.size()) {
                    return nullptr;
                }
                pending_renames[idx] = target;
            }
        }

        std::unordered_set<std::string> final_names;
        final_names.reserve(cloned->slots.size());
        for (size_t i = 0; i < cloned->slots.size(); ++i) {
            auto it = pending_renames.find(i);
            const std::string &effective = (it != pending_renames.end()) ? it->second : cloned->slots[i].name;
            if (!final_names.insert(effective).second) {
                return nullptr;
            }
        }

        std::vector<std::pair<size_t, bool>> pending_flags;
        auto collect_required_flag = [&](const char *field, bool flag_val) -> bool {
            if (!doc.contains(field)) {
                return true;
            }
            const auto &arr = doc[field];
            if (!arr.is_array()) {
                return false;
            }
            for (const auto &el : arr.array_range()) {
                if (!el.is_string()) {
                    return false;
                }
                const std::string key = el.as<std::string>();
                size_t idx = find_slot_index(key);
                if (idx >= cloned->slots.size()) {
                    for (const auto &[r_idx, r_target] : pending_renames) {
                        if (r_target == key) {
                            idx = r_idx;
                            break;
                        }
                    }
                }
                if (idx >= cloned->slots.size()) {
                    return false;
                }
                pending_flags.emplace_back(idx, flag_val);
            }
            return true;
        };

        if (!collect_required_flag("required", true) || !collect_required_flag("optional", false)) {
            return nullptr;
        }

        for (const auto &[idx, target] : pending_renames) {
            const std::string old_name = cloned->slots[idx].name;
            if (old_name != target) {
                cloned->slots[idx].name = target;
                cloned->metadata.slot_aliases.emplace_back(old_name, target);
            }
        }

        for (const auto &[idx, flag_val] : pending_flags) {
            cloned->slots[idx].required = flag_val;
        }

        cloned->metadata.parent_version = orig_version;
        cloned->metadata.version_hash = compute_model_version_hash(*cloned);
        return cloned;
    } catch (...) {
        return nullptr;
    }
}

} // namespace eidos
