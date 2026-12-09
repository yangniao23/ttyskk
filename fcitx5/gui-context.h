#ifndef FCITX5_TTYSKK_GUI_CONTEXT_H
#define FCITX5_TTYSKK_GUI_CONTEXT_H

#include <fcitx-utils/capabilityflags.h>
#include <fcitx-utils/utf8.h>
#include <fcitx/surroundingtext.h>

#include <algorithm>
#include <string>
#include <utility>

namespace fcitx::ttyskk_context {

enum class Scope { Around, Preceding };
enum class Status { Ready, NoSupport, Invalid, Sensitive, AwaitingUpdate };

inline bool contextPermitted(CapabilityFlags flags) {
    return flags.test(CapabilityFlag::SurroundingText) &&
           !flags.testAny(CapabilityFlag::PasswordOrSensitive);
}

/* Per InputContext, not shared when Fcitx shares IM state across fields. The
 * frontend is the source of truth; neither a key sequence nor elapsed time
 * can reconstruct a lost snapshot. */
class Freshness {
public:
    bool awaitingUpdate() const { return awaitingUpdate_; }
    void invalidate() { awaitingUpdate_ = true; }
    void refreshed(CapabilityFlags flags) {
        awaitingUpdate_ = !contextPermitted(flags);
    }
    void capabilitiesChanged(CapabilityFlags oldFlags, CapabilityFlags newFlags) {
        // Never revive a cached snapshot just because a field becomes public
        // or a previously missing capability starts being advertised.
        if (contextPermitted(oldFlags) != contextPermitted(newFlags)) {
            invalidate();
        }
    }

private:
    bool awaitingUpdate_ = false;
};

struct Snapshot {
    Status status;
    std::string text;
    size_t cursor = 0;
};

inline Snapshot prepare(CapabilityFlags flags, const SurroundingText &source,
                        const Freshness &freshness, Scope scope) {
    if (flags.testAny(CapabilityFlag::PasswordOrSensitive)) {
        return {Status::Sensitive, {}};
    }
    if (!flags.test(CapabilityFlag::SurroundingText)) {
        return {Status::NoSupport, {}};
    }
    if (!source.isValid()) {
        return {Status::Invalid, {}};
    }
    if (freshness.awaitingUpdate()) {
        return {Status::AwaitingUpdate, {}};
    }

    const auto &text = source.text();
    const auto start = std::min(source.cursor(), source.anchor());
    const auto end = std::max(source.cursor(), source.anchor());
    // Fcitx's cursor and anchor count Unicode code points, not UTF-8 bytes.
    const auto a = utf8::ncharByteLength(text.begin(), start);
    const auto b = utf8::ncharByteLength(text.begin(), end);
    if (a < 0 || b < a || size_t(b) > text.size()) {
        return {Status::Invalid, {}};
    }

    // A selected range will be replaced on commit; don't use it as evidence
    // for the replacement. Anchor direction must not affect the result.
    if (scope == Scope::Preceding) {
        return {Status::Ready, text.substr(0, size_t(a)), start};
    }
    if (start == end) {
        return {Status::Ready, text, start};
    }
    auto effective = text.substr(0, size_t(a));
    // Separate the two sides so a cue cannot be fabricated across the gap.
    if (a > 0 && size_t(b) < text.size()) {
        effective += '\n';
    }
    effective.append(text, size_t(b), std::string::npos);
    return {Status::Ready, std::move(effective), start};
}

} // namespace fcitx::ttyskk_context

#endif
