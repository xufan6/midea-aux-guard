#pragma once
#include <cstdint>

namespace esphome::midea_aux_guard::storage {
// Metadata describes a transaction, never a durable authorization to burn.
enum class Stage : uint8_t { Plain = 0, Reserved = 1, Encrypted = 4, ResetPlain = 5, ResetEncrypted = 6 };
enum class Action { LoadPlain, LoadSecure, Reset, Stop };

constexpr Action action(Stage stage, bool bound, bool unclaimed) {
    switch (stage) {
        case Stage::Plain: return unclaimed ? Action::LoadPlain : Action::Stop;
        case Stage::ResetPlain: return unclaimed ? Action::Reset : Action::Stop;
        case Stage::Encrypted: return bound ? Action::LoadSecure : Action::Stop;
        case Stage::ResetEncrypted: return bound ? Action::Reset : Action::Stop;
        default: return Action::Stop;
    }
}

// Only fully erased partitions can enter setup with a missing binding.
// A negative inventory indicates an eFuse read or protection error.
enum class Unbound { Fresh, Recover, Stop };
constexpr Unbound unbound(bool meta_empty, bool store_empty, int slots) {
    if (!meta_empty || !store_empty || slots < 0 || slots > 0x3f) return Unbound::Stop;
    return slots ? Unbound::Recover : Unbound::Fresh;
}

constexpr bool offered(int mask, unsigned slot) {
    return mask > 0 && mask <= 0x3f && slot < 6 && (mask & (1u << slot));
}

// Bind both edges of a press to one interface and one network lifetime.
enum class Context { None, Setup, Home };
enum class ButtonAction { Ignore, Encrypt, Upload, Enroll };

class Confirmation {
 public:
    bool arm(int64_t now, unsigned generation) {
        if (active(now)) return false;
        expires_ = now + 60000;
        request_ = generation;
        pressed_ = Context::None;  // Already held when the web request arrived.
        return true;
    }
    void press(Context context, unsigned generation) {
        pressed_ = context;
        press_generation_ = generation;
    }
    ButtonAction release(int64_t now, Context context, unsigned generation, bool tap) {
        const bool same = context == pressed_ && generation == press_generation_;
        const bool authorized = active(now) && generation == request_;
        cancel();
        if (!same) return ButtonAction::Ignore;
        if (context == Context::Home) return tap ? ButtonAction::Upload : ButtonAction::Enroll;
        return tap && context == Context::Setup && authorized ? ButtonAction::Encrypt : ButtonAction::Ignore;
    }
    void cancel() { expires_ = 0; pressed_ = Context::None; }
    bool active(int64_t now) const { return now < expires_; }
    int remaining(int64_t now) const { return active(now) ? int((expires_ - now + 999) / 1000) : 0; }
 private:
    int64_t expires_{};
    unsigned request_{}, press_generation_{};
    Context pressed_{Context::None};
};
}  // namespace esphome::midea_aux_guard::storage
