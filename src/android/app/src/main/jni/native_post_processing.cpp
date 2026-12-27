// SPDX-FileCopyrightText: Copyright 2026 Eden Emulator Project
// SPDX-License-Identifier: GPL-3.0-or-later

#include <array>
#include <memory>
#include <string>
#include <vector>

#include <fmt/format.h>
#include <jni.h>
#include <nlohmann/json.hpp>

#include "common/android/android_common.h"
#ifdef HAS_RESHADE
#include "android_config.h"
#include "video_core/post_processing/fx_chain.h"
#include "common/settings.h"
#include "video_core/post_processing/fx_effect.h"
#include "video_core/post_processing/fx_preset.h"

extern std::unique_ptr<AndroidConfig> per_game_config;
#endif

namespace {

#ifdef HAS_RESHADE
bool EditingPerGame() {
    return per_game_config != nullptr;
}

void BeginFxEdit() {
    if (!EditingPerGame()) {
        return;
    }
    VideoCore::UsePerGameFxSettings();
}

nlohmann::json SerializeUniform(const VideoCore::FxUniformDesc& uniform) {
    nlohmann::json out;
    out["name"] = uniform.name;
    out["label"] = uniform.label;
    out["tooltip"] = uniform.tooltip;
    out["category"] = uniform.category;
    out["kind"] = static_cast<int>(uniform.kind);
    out["uiType"] = static_cast<int>(uniform.ui_type);
    out["components"] = uniform.components;
    out["min"] = uniform.ui_min;
    out["max"] = uniform.ui_max;
    out["step"] = uniform.ui_step;
    out["items"] = uniform.items;

    nlohmann::json defaults = nlohmann::json::array();
    for (u32 i = 0; i < uniform.components; ++i) {
        defaults.push_back(uniform.default_value[i]);
    }
    out["defaults"] = defaults;

    return out;
}

std::array<f32, 4> DefaultValueOf(size_t index, const std::string& uniform) {
    const auto entries = VideoCore::FxChain::Instance().Entries();
    if (index >= entries.size()) {
        return {};
    }
    const VideoCore::FxEffectDesc* effect = VideoCore::FindFxEffect(entries[index].file);
    if (effect == nullptr) {
        return {};
    }
    const VideoCore::FxUniformDesc* desc = VideoCore::FindFxUniform(*effect, uniform);
    if (desc == nullptr) {
        return {};
    }
    return desc->default_value;
}
#endif

} // Anonymous namespace

extern "C" {

jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_getCatalogJson(JNIEnv* env,
                                                                         jobject obj) {
    nlohmann::json out = nlohmann::json::array();

#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().DropUnknownEntries();

    for (const auto& effect : VideoCore::GetFxCatalog()) {
        nlohmann::json entry;
        entry["file"] = effect.file;
        entry["name"] = effect.name;
        entry["label"] = effect.label;
        entry["description"] = effect.description;
        entry["error"] = effect.error;
        entry["techniques"] = effect.techniques;

        nlohmann::json uniforms = nlohmann::json::array();
        for (const auto& uniform : effect.uniforms) {
            uniforms.push_back(SerializeUniform(uniform));
        }
        entry["uniforms"] = uniforms;

        out.push_back(entry);
    }
#endif

    return Common::Android::ToJString(env, out.dump());
}

jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_getChainJson(JNIEnv* env, jobject obj) {
    nlohmann::json out = nlohmann::json::array();

#ifdef HAS_RESHADE
    for (const auto& entry : VideoCore::FxChain::Instance().Entries()) {
        nlohmann::json item;
        item["file"] = entry.file;
        item["technique"] = entry.technique;

        nlohmann::json values = nlohmann::json::object();
        for (const auto& [name, value] : entry.values) {
            values[name] = {value[0], value[1], value[2], value[3]};
        }
        item["values"] = values;

        out.push_back(item);
    }
#endif

    return Common::Android::ToJString(env, out.dump());
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_append(JNIEnv* env, jobject obj,
                                                               jstring jfile, jstring jtechnique) {
#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().Append(Common::Android::GetJString(env, jfile),
                                          Common::Android::GetJString(env, jtechnique));
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_replace(JNIEnv* env, jobject obj,
                                                                jint index, jstring jfile,
                                                                jstring jtechnique) {
#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().Replace(static_cast<size_t>(index),
                                           Common::Android::GetJString(env, jfile),
                                           Common::Android::GetJString(env, jtechnique));
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_remove(JNIEnv* env, jobject obj,
                                                               jint index) {
#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().Remove(static_cast<size_t>(index));
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_move(JNIEnv* env, jobject obj, jint index,
                                                             jint delta) {
#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().Move(static_cast<size_t>(index), delta);
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_resetValues(JNIEnv* env, jobject obj,
                                                                    jint index) {
#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().ResetValues(static_cast<size_t>(index));
#endif
}

jfloat Java_io_github_zortos293_lichii_utils_NativePostProcessing_getValue(JNIEnv* env, jobject obj,
                                                                   jint index, jstring juniform,
                                                                   jint component) {
#ifdef HAS_RESHADE
    if (component < 0 || component >= 4) {
        return 0.0f;
    }
    const auto value = VideoCore::FxChain::Instance().GetValue(
        static_cast<size_t>(index), Common::Android::GetJString(env, juniform));
    return value[static_cast<size_t>(component)];
#else
    return 0.0f;
#endif
}

jboolean Java_io_github_zortos293_lichii_utils_NativePostProcessing_hasValue(JNIEnv* env, jobject obj,
                                                                     jint index,
                                                                     jstring juniform) {
#ifdef HAS_RESHADE
    return static_cast<jboolean>(VideoCore::FxChain::Instance().HasValue(
        static_cast<size_t>(index), Common::Android::GetJString(env, juniform)));
#else
    return static_cast<jboolean>(false);
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_setValue(JNIEnv* env, jobject obj,
                                                                  jint index, jstring juniform,
                                                                  jint component, jfloat value) {
#ifdef HAS_RESHADE
    if (component < 0 || component >= 4) {
        return;
    }
    const std::string uniform = Common::Android::GetJString(env, juniform);
    auto& chain = VideoCore::FxChain::Instance();
    const auto slot = static_cast<size_t>(index);

    auto current = chain.GetValue(slot, uniform);
    if (!chain.HasValue(slot, uniform)) {
        current = DefaultValueOf(slot, uniform);
    }

    current[static_cast<size_t>(component)] = value;
    chain.SetValue(slot, uniform, current);
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_store(JNIEnv* env, jobject obj) {
#ifdef HAS_RESHADE
    BeginFxEdit();
    VideoCore::FxChain::Instance().StoreToSettings();
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_reload(JNIEnv* env, jobject obj) {
#ifdef HAS_RESHADE
    if (!EditingPerGame()) {
        VideoCore::UseGlobalFxSettings();
    }
    VideoCore::FxChain::Instance().LoadFromSettings();
#endif
}

// Arnix: the effects as they are, "<the game's own>=<on>=<preset>=<chain>", to put back when the
// player cancels. Preset names have no '=' in them.
jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_arnixEffects(JNIEnv* env,
                                                                                jobject obj) {
#ifdef HAS_RESHADE
    return Common::Android::ToJString(
        env, fmt::format("{}={}={}={}",
                         Settings::values.post_shader_enabled.UsingGlobal() ? 0 : 1,
                         Settings::values.post_shader_enabled.GetValue() ? 1 : 0,
                         VideoCore::GetActiveFxPreset(),
                         VideoCore::SerializeFxChain(VideoCore::FxChain::Instance().Entries())));
#else
    return Common::Android::ToJString(env, "");
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_arnixRestoreEffects(
    JNIEnv* env, jobject obj, jstring j_effects) {
#ifdef HAS_RESHADE
    const std::string effects = Common::Android::GetJString(env, j_effects);
    const auto preset_at = effects.find('=', 2);
    const auto chain_at =
        preset_at == std::string::npos ? preset_at : effects.find('=', preset_at + 1);
    if (chain_at == std::string::npos) {
        return;
    }
    if (effects.starts_with('1')) {
        VideoCore::UsePerGameFxSettings();
    } else {
        VideoCore::UseGlobalFxSettings();
    }
    Settings::values.post_shader_chain.SetValue(effects.substr(chain_at + 1));
    VideoCore::FxChain::Instance().LoadFromSettings();
    VideoCore::SetActiveFxPreset(effects.substr(preset_at + 1, chain_at - preset_at - 1));
    Settings::values.post_shader_enabled.SetValue(effects[2] == '1');
#endif
}

// Arnix: the game has no effects of its own any more and uses the ones for all games.
void Java_io_github_zortos293_lichii_utils_NativePostProcessing_arnixUseGlobalEffects(
    JNIEnv* env, jobject obj) {
#ifdef HAS_RESHADE
    VideoCore::UseGlobalFxSettings();
    VideoCore::FxChain::Instance().LoadFromSettings();
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_clearChain(JNIEnv* env, jobject obj) {
#ifdef HAS_RESHADE
    VideoCore::FxChain::Instance().Clear();
#endif
}

jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_getShaderDirectory(JNIEnv* env,
                                                                              jobject obj) {
#ifdef HAS_RESHADE
    return Common::Android::ToJString(env, VideoCore::GetFxRootDirectory().string());
#else
    return Common::Android::ToJString(env, "");
#endif
}

jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_getPresetsJson(JNIEnv* env,
                                                                          jobject obj) {
    nlohmann::json out = nlohmann::json::array();
#ifdef HAS_RESHADE
    VideoCore::ReloadFxPresetCatalog();

    for (const auto& preset : VideoCore::GetFxPresetCatalog()) {
        nlohmann::json entry;
        entry["name"] = preset.name;
        entry["description"] = preset.description;
        entry["bundled"] = preset.bundled;
        out.push_back(entry);
    }
#endif
    return Common::Android::ToJString(env, out.dump());
}

jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_getActivePreset(JNIEnv* env,
                                                                           jobject obj) {
#ifdef HAS_RESHADE
    return Common::Android::ToJString(env, VideoCore::GetActiveFxPreset());
#else
    return Common::Android::ToJString(env, "");
#endif
}

jboolean Java_io_github_zortos293_lichii_utils_NativePostProcessing_isPresetModified(JNIEnv* env,
                                                                             jobject obj) {
#ifdef HAS_RESHADE
    return static_cast<jboolean>(VideoCore::IsActiveFxPresetModified());
#else
    return static_cast<jboolean>(false);
#endif
}

jboolean Java_io_github_zortos293_lichii_utils_NativePostProcessing_applyPreset(JNIEnv* env, jobject obj,
                                                                        jstring jname) {
#ifdef HAS_RESHADE
    BeginFxEdit();
    return static_cast<jboolean>(
        VideoCore::ApplyFxPreset(Common::Android::GetJString(env, jname)));
#else
    return static_cast<jboolean>(false);
#endif
}

jboolean Java_io_github_zortos293_lichii_utils_NativePostProcessing_savePreset(JNIEnv* env, jobject obj,
                                                                       jstring jname,
                                                                       jstring jdescription) {
#ifdef HAS_RESHADE
    BeginFxEdit();
    return static_cast<jboolean>(
        VideoCore::SaveFxPreset(Common::Android::GetJString(env, jname),
                                Common::Android::GetJString(env, jdescription)));
#else
    return static_cast<jboolean>(false);
#endif
}

jboolean Java_io_github_zortos293_lichii_utils_NativePostProcessing_deletePreset(JNIEnv* env, jobject obj,
                                                                         jstring jname) {
#ifdef HAS_RESHADE
    BeginFxEdit();
    return static_cast<jboolean>(
        VideoCore::DeleteFxPreset(Common::Android::GetJString(env, jname)));
#else
    return static_cast<jboolean>(false);
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_clearPreset(JNIEnv* env, jobject obj) {
#ifdef HAS_RESHADE
    BeginFxEdit();
    VideoCore::SetActiveFxPreset(std::string_view());
#endif
}

jboolean Java_io_github_zortos293_lichii_utils_NativePostProcessing_isEnabled(JNIEnv* env, jobject obj) {
#ifdef HAS_RESHADE
    return static_cast<jboolean>(Settings::values.post_shader_enabled.GetValue());
#else
    return static_cast<jboolean>(false);
#endif
}

void Java_io_github_zortos293_lichii_utils_NativePostProcessing_setEnabled(JNIEnv* env, jobject obj,
                                                                   jboolean enabled) {
#ifdef HAS_RESHADE
    BeginFxEdit();
    Settings::values.post_shader_enabled.SetValue(enabled != JNI_FALSE);
#endif
}

jstring Java_io_github_zortos293_lichii_utils_NativePostProcessing_getPresetDirectory(JNIEnv* env,
                                                                              jobject obj) {
#ifdef HAS_RESHADE
    return Common::Android::ToJString(env, VideoCore::GetFxPresetDirectory().string());
#else
    return Common::Android::ToJString(env, "");
#endif
}

// Arnix: brightness, contrast, saturation and gamma after the effects, never stored in settings.
void Java_io_github_zortos293_lichii_utils_NativePostProcessing_setArnixColour(
    JNIEnv* env, jobject obj, jfloat brightness, jfloat contrast, jfloat saturation,
    jfloat gamma) {
    std::vector<VideoCore::FxChainEntry> extra;
    const auto near = [](float a, float b) { return a - b < 0.005f && b - a < 0.005f; };
    if (!(near(brightness, 0.0f) && near(contrast, 1.0f) && near(saturation, 1.0f) &&
          near(gamma, 1.0f))) {
        VideoCore::FxChainEntry entry;
        entry.file = "ArnixColor.fx";
        entry.technique = "ArnixColor";
        entry.values["Brightness"] = {brightness, 0, 0, 0};
        entry.values["Contrast"] = {contrast, 0, 0, 0};
        entry.values["Saturation"] = {saturation, 0, 0, 0};
        entry.values["Gamma"] = {gamma, 0, 0, 0};
        extra.push_back(std::move(entry));
    }
    VideoCore::FxChain::Instance().SetExtraEntries(std::move(extra));
}

} // extern "C"
