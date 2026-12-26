cmake_minimum_required(VERSION 3.22)
project(Fatboard VERSION 0.19.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

# MSVC: compile the files of one target in parallel (VS only parallelises whole targets otherwise)
if(MSVC)
  add_compile_options(/MP)
endif()
# Link-time optimisation makes release builds a little faster at runtime but
# doubles link time on Windows. Off for test builds, on for tagged releases.
option(FATBOARD_LTO "Link-time optimisation" OFF)

# macOS: universal binaries (Intel + Apple Silicon) when building on a Mac
if(APPLE)
  set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "" FORCE)
  set(CMAKE_OSX_DEPLOYMENT_TARGET "11.0" CACHE STRING "" FORCE)
endif()

# JUCE: use the local folder if present (git submodule / clone), else fetch it
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/JUCE/CMakeLists.txt")
  add_subdirectory(JUCE)
else()
  include(FetchContent)
  FetchContent_Declare(JUCE
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG 8.0.4
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(JUCE)
endif()

# ---- Embedded assets (fonts) ------------------------------------------------
juce_add_binary_data(FatboardAssets
  NAMESPACE FatboardAssets
  SOURCES
    Assets/Aluminium.jpg
    Assets/InterMedium.ttf
    Assets/InterSemiBold.ttf)

# ---- Licensing (plugin <-> mikser.app account) ------------------------------
# OFF: every plugin is open (development builds, and until the shop is live).
# ON:  paid plugins run in demo mode until the user logs in. Needs the public key
#      from `npm run keys` in fatboard-web:
#      cmake -DFATBOARD_LICENSING=ON -DFATBOARD_LICENSE_PUBKEY=<64 hex chars> [-DFATBOARD_API_URL=https://mikser.app]
option(FATBOARD_LICENSING "Paid plugins need a mikser.app login" OFF)
set(FATBOARD_LICENSE_PUBKEY "" CACHE STRING "Ed25519 public key (hex) the license tokens are checked against")
set(FATBOARD_API_URL "https://mikser.app" CACHE STRING "Where the plugins log in")
if(FATBOARD_LICENSING AND NOT FATBOARD_LICENSE_PUBKEY MATCHES "^[0-9a-fA-F]+$")
  message(FATAL_ERROR "FATBOARD_LICENSING=ON needs -DFATBOARD_LICENSE_PUBKEY=<64 hex chars>")
endif()

# Ed25519 signature check (vendored, zlib license, see ThirdParty/ed25519)
add_library(fatboard_ed25519 STATIC
  ThirdParty/ed25519/verify.c ThirdParty/ed25519/ge.c ThirdParty/ed25519/fe.c
  ThirdParty/ed25519/sc.c ThirdParty/ed25519/sha512.c)
target_include_directories(fatboard_ed25519 PUBLIC ThirdParty/ed25519)
set_target_properties(fatboard_ed25519 PROPERTIES POSITION_INDEPENDENT_CODE ON)

# ---- Shared code -------------------------------------------------------------
set(FATBOARD_COMMON_SOURCES
  Source/Common/FatboardLookAndFeel.cpp
  Source/Common/FatboardLookAndFeel.h
  Source/Common/FatboardWidgets.h
  Source/Common/CleanupEngine.h
  Source/Common/VoiceCurve.h
  Source/Common/AirEngine.h
  Source/Common/License/LicenseClient.cpp
  Source/Common/License/LicenseClient.h
  Source/Common/License/LicenseBar.h)

set(FATBOARD_FORMATS VST3 Standalone)
if(APPLE)
  list(APPEND FATBOARD_FORMATS AU)
endif()

function(fatboard_configure target)
  target_compile_definitions(${target} PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_VST3_CAN_REPLACE_VST2=0
    JUCE_DISPLAY_SPLASH_SCREEN=0
    FATBOARD_LICENSING=$<BOOL:${FATBOARD_LICENSING}>
    FATBOARD_LICENSE_PUBKEY="${FATBOARD_LICENSE_PUBKEY}"
    FATBOARD_API_URL="${FATBOARD_API_URL}")
  target_include_directories(${target} PRIVATE Source/Common/License)
  target_link_libraries(${target} PRIVATE
    fatboard_ed25519
    FatboardAssets
    juce::juce_audio_utils
    juce::juce_dsp
    PUBLIC
    juce::juce_recommended_config_flags
    juce::juce_recommended_warning_flags)
  if(FATBOARD_LTO)
    target_link_libraries(${target} PUBLIC juce::juce_recommended_lto_flags)
  endif()
  target_include_directories(${target} PRIVATE Source/Common)
endfunction()

# ---- Scrub (free) ------------------------------------------------
juce_add_plugin(Scrub
  PRODUCT_NAME "Mikser Clean"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.scrub"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fscr
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx EQ Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(Scrub PRIVATE
  Source/Scrub/CleanupProcessor.cpp
  Source/Scrub/CleanupProcessor.h
  Source/Scrub/CleanupEditor.cpp
  Source/Scrub/CleanupEditor.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Scrub)

# ---- Scrub Pro ------------------------------------------------------------
juce_add_plugin(ScrubPro
  PRODUCT_NAME "Mikser Clean Pro"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.scrubpro"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fspr
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx EQ Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(ScrubPro PRIVATE
  Source/ScrubPro/ProProcessor.cpp
  Source/ScrubPro/ProProcessor.h
  Source/ScrubPro/ProEditor.cpp
  Source/ScrubPro/ProEditor.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(ScrubPro)

# ---- Harun (templates for a recorded double / harmony: L/R layer, Scrub-matched EQ, hall + echo) ----
juce_add_plugin(Harun
  PRODUCT_NAME "Mikser Stack"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.harun"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fhar
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Spatial
  AU_MAIN_TYPE kAudioUnitType_Effect)

target_sources(Harun PRIVATE
  Source/Harun/HarunProcessor.cpp
  Source/Harun/HarunProcessor.h
  Source/Harun/HarunEditor.cpp
  Source/Harun/HarunEditor.h
  Source/Harun/HarunEngine.h
  Source/Harun/HarunSpace.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Harun)
target_include_directories(Harun PRIVATE Source/Harun)

# ---- Smash (drum bus) ----------------------------------------------------------
juce_add_plugin(Smash
  PRODUCT_NAME "Mikser Drum Bus"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.smash"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fsms
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Smash PRIVATE
  Source/Smash/SmashProcessor.cpp Source/Smash/SmashProcessor.h
  Source/Smash/SmashEditor.cpp Source/Smash/SmashEditor.h
  Source/Smash/SmashEngine.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Smash)
target_include_directories(Smash PRIVATE Source/Smash)

# ---- Sog (reverse reverb: capture, render, drag the swell into the playlist) ------
juce_add_plugin(Sog
  PRODUCT_NAME "Mikser Swell"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.sog"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fsog
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Reverb
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Sog PRIVATE
  Source/Sog/SogProcessor.cpp Source/Sog/SogProcessor.h
  Source/Sog/SogEditor.cpp Source/Sog/SogEditor.h
  Source/Sog/SogRenderer.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Sog)
target_include_directories(Sog PRIVATE Source/Sog)

# ---- Samt (optical vocal leveller, stereo) -----------------------------------------
juce_add_plugin(Samt
  PRODUCT_NAME "Mikser Smooth Comp"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.samt"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fsmt
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Samt PRIVATE
  Source/Samt/SamtProcessor.cpp Source/Samt/SamtProcessor.h
  Source/Samt/SamtEditor.cpp Source/Samt/SamtEditor.h
  Source/Samt/SamtEngine.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Samt)
target_include_directories(Samt PRIVATE Source/Samt)

# ---- Funke (ideas as MIDI: chords, melody, bass per vibe; can follow a drum loop) ---
juce_add_plugin(Funke
  PRODUCT_NAME "Mikser Ideas"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.funke"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Ffnk
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument
  AU_MAIN_TYPE kAudioUnitType_MusicDevice)
target_sources(Funke PRIVATE
  Source/Funke/FunkeProcessor.cpp Source/Funke/FunkeProcessor.h
  Source/Funke/FunkeEditor.cpp Source/Funke/FunkeEditor.h
  Source/Funke/FunkeGen.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Funke)
target_compile_definitions(Funke PUBLIC JUCE_USE_MP3AUDIOFORMAT=1)
target_include_directories(Funke PRIVATE Source/Funke)

# ---- Dig (PRIVATE tool, not a product: sample an old song – tempo, key, loop, chops) ----
juce_add_plugin(Dig
  PRODUCT_NAME "Mikser Sampler"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.dig"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fdig
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Sampler
  AU_MAIN_TYPE kAudioUnitType_MusicDevice)
target_sources(Dig PRIVATE
  Source/Dig/DigProcessor.cpp Source/Dig/DigProcessor.h
  Source/Dig/DigEditor.cpp Source/Dig/DigEditor.h
  Source/Dig/DigAnalysis.h Source/Dig/DigRender.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Dig)
target_compile_definitions(Dig PUBLIC JUCE_USE_MP3AUDIOFORMAT=1)
target_include_directories(Dig PRIVATE Source/Dig)

# ---- Tap (PRIVATE tool: finger drumming on Q W E R, records a loop, drags out MIDI) ----
juce_add_plugin(Tap
  PRODUCT_NAME "Mikser Finger Drums"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.tap"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Ftap
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  EDITOR_WANTS_KEYBOARD_FOCUS TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Drum
  AU_MAIN_TYPE kAudioUnitType_MusicDevice)
target_sources(Tap PRIVATE
  Source/Tap/TapProcessor.cpp Source/Tap/TapProcessor.h
  Source/Tap/TapEditor.cpp Source/Tap/TapEditor.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Tap)
target_compile_definitions(Tap PUBLIC JUCE_USE_MP3AUDIOFORMAT=1)
target_include_directories(Tap PRIVATE Source/Tap)

# ---- Platz (PRIVATE tool for now: on the beat bus, vocal on the sidechain – the beat steps aside where the voice is) ----
juce_add_plugin(Platz
  PRODUCT_NAME "Mikser Duck"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.platz"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fplz
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics EQ
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Platz PRIVATE
  Source/Platz/PlatzProcessor.cpp Source/Platz/PlatzProcessor.h
  Source/Platz/PlatzEditor.cpp Source/Platz/PlatzEditor.h
  Source/Platz/PlatzEngine.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Platz)
target_include_directories(Platz PRIVATE Source/Platz)

# ---- Biss (fast FET-style compressor, the "76" kind) ----
juce_add_plugin(Biss
  PRODUCT_NAME "Mikser Fast Comp"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.biss"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fbis
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Biss PRIVATE
  Source/Biss/BissPlugin.cpp Source/Biss/BissEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Biss)
target_include_directories(Biss PRIVATE Source/Biss)

# ---- DeEss (gentle de-esser for vocals) ----
juce_add_plugin(DeEss
  PRODUCT_NAME "Mikser De-Ess"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.deess"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fdes
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(DeEss PRIVATE
  Source/DeEss/DeEssPlugin.cpp Source/DeEss/DeEssEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(DeEss)
target_include_directories(DeEss PRIVATE Source/DeEss)

# ---- Verb (reverb made for vocals) ----
juce_add_plugin(Verb
  PRODUCT_NAME "Mikser Reverb"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.verb"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fvrb
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Reverb
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Verb PRIVATE
  Source/Verb/VerbPlugin.cpp Source/Verb/VerbEngine.h Source/Verb/SpaceEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Verb)
target_include_directories(Verb PRIVATE Source/Verb)

# ---- Limit (clean brickwall limiter for the master) ----
juce_add_plugin(Limit
  PRODUCT_NAME "Mikser Limit"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.limit"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Flim
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics Mastering
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Limit PRIVATE
  Source/Limit/LimitPlugin.cpp Source/Limit/LimitEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Limit)
target_include_directories(Limit PRIVATE Source/Limit)

# ---- Eq (eight band channel EQ with analyzer, matched filters) ----
juce_add_plugin(Eq
  PRODUCT_NAME "Mikser EQ"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.eq"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fequ
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx EQ
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Eq PRIVATE
  Source/Eq/EqPlugin.cpp Source/Eq/EqEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Eq)
target_include_directories(Eq PRIVATE Source/Eq)

# ---- Comp ----
juce_add_plugin(Comp
  PRODUCT_NAME "Mikser Comp"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.comp"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fcmp
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Comp PRIVATE
  Source/Comp/CompPlugin.cpp Source/Comp/CompEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Comp)
target_include_directories(Comp PRIVATE Source/Comp)

# ---- Multi ----
juce_add_plugin(Multi
  PRODUCT_NAME "Mikser Multiband"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.multi"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fmlt
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Dynamics Mastering
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Multi PRIVATE
  Source/Multi/MultiPlugin.cpp Source/Multi/MultiEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Multi)
target_include_directories(Multi PRIVATE Source/Multi)

# ---- Loud ----
juce_add_plugin(Loud
  PRODUCT_NAME "Mikser Loudness"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.loud"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Flud
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Analyzer Mastering
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Loud PRIVATE
  Source/Loud/LoudPlugin.cpp Source/Loud/LoudEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Loud)
target_include_directories(Loud PRIVATE Source/Loud)


# ---- Shot (instrument: pulls one clean note out of a sample and plays it on the keys) ----
juce_add_plugin(Shot
  PRODUCT_NAME "Mikser One-Shot"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.shot"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fsht
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH TRUE
  NEEDS_MIDI_INPUT TRUE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Instrument Sampler
  AU_MAIN_TYPE kAudioUnitType_MusicDevice)
target_sources(Shot PRIVATE
  Source/Shot/ShotPlugin.cpp Source/Shot/ShotEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Shot)
target_compile_definitions(Shot PUBLIC JUCE_USE_MP3AUDIOFORMAT=1)
target_include_directories(Shot PRIVATE Source/Shot)

# ---- Echo (vocal delay from clean to worn tape) ----
juce_add_plugin(Echo
  PRODUCT_NAME "Mikser Delay"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.echo"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fech
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Delay
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Echo PRIVATE
  Source/Echo/EchoPlugin.cpp Source/Echo/EchoEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Echo)
target_include_directories(Echo PRIVATE Source/Echo)

# ---- Zwilling (makes the double you did not record) ----
juce_add_plugin(Zwilling
  PRODUCT_NAME "Mikser Double"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.zwilling"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fzwi
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Modulation
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Zwilling PRIVATE
  Source/Zwilling/ZwillingPlugin.cpp Source/Zwilling/ZwillingEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Zwilling)
target_include_directories(Zwilling PRIVATE Source/Zwilling)

# ---- Glut (saturation with a focus, 4x oversampled) ----
juce_add_plugin(Glut
  PRODUCT_NAME "Mikser Drive"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.glut"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fglu
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Distortion
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Glut PRIVATE
  Source/Glut/GlutPlugin.cpp Source/Glut/GlutEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Glut)
target_include_directories(Glut PRIVATE Source/Glut)

# ---- Ton (real-time pitch correction) ----
juce_add_plugin(Ton
  PRODUCT_NAME "Mikser Tune"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.ton"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fton
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx "Pitch Shift"
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Ton PRIVATE
  Source/Ton/TonPlugin.cpp Source/Ton/TonEngine.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Ton)
target_include_directories(Ton PRIVATE Source/Ton)

# ---- Pinsel (effects you paint onto single words: throw, delay, reverb, stutter, tape stop, demon, DJ spin) ----
juce_add_plugin(Pinsel
  PRODUCT_NAME "Mikser Paint"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.pinsel"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fpin
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Delay Reverb
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Pinsel PRIVATE
  Source/Pinsel/PinselPlugin.cpp Source/Pinsel/PinselProcessor.h Source/Pinsel/PinselEngine.h Source/Pinsel/PinselAlign.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Pinsel)
target_include_directories(Pinsel PRIVATE Source/Pinsel Source/Echo Source/Verb)

# ---- Harmony (sing an idea into the mic: chords, 808 and harmony voices that fit, as MIDI) ----
juce_add_plugin(Harmony
  PRODUCT_NAME "Mikser Harmony"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.harmony"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Fhmy
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Tools
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Harmony PRIVATE
  Source/Harmony/HarmonyPlugin.cpp Source/Harmony/HarmonyBrain.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Harmony)
target_include_directories(Harmony PRIVATE Source/Harmony)

# ---- Rummelo (drums in, music out: hears a drum loop and writes chords, 808 and a melody for it, as MIDI) ----
juce_add_plugin(Rummelo
  PRODUCT_NAME "Mikser Rummelo"
  COMPANY_NAME "Mikser by Avko"
  BUNDLE_ID "com.fatboard.rummelo"
  PLUGIN_MANUFACTURER_CODE Fatb
  PLUGIN_CODE Frum
  FORMATS ${FATBOARD_FORMATS}
  IS_SYNTH FALSE
  NEEDS_MIDI_INPUT FALSE
  COPY_PLUGIN_AFTER_BUILD FALSE
  VST3_CATEGORIES Fx Tools
  AU_MAIN_TYPE kAudioUnitType_Effect)
target_sources(Rummelo PRIVATE
  Source/Rummelo/RummeloPlugin.cpp Source/Rummelo/RummeloBrain.h Source/Harmony/HarmonyBrain.h Source/Common/FatboardKit.h
  ${FATBOARD_COMMON_SOURCES})
fatboard_configure(Rummelo)
target_include_directories(Rummelo PRIVATE Source/Rummelo Source/Harmony)

# ---- Offline engine test (optional) -----------------------------------------
option(FATBOARD_BUILD_TESTS "Build the offline engine test" OFF)
if(FATBOARD_BUILD_TESTS)
  juce_add_console_app(FatboardEngineTest PRODUCT_NAME "FatboardEngineTest")
  target_sources(FatboardEngineTest PRIVATE Tests/EngineTest.cpp)
  target_include_directories(FatboardEngineTest PRIVATE Source/Common)
  target_compile_definitions(FatboardEngineTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(FatboardEngineTest PRIVATE juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)


  juce_add_console_app(HarunTest PRODUCT_NAME "HarunTest")
  target_sources(HarunTest PRIVATE Tests/HarunTest.cpp)
  target_include_directories(HarunTest PRIVATE Source/Common Source/Harun)
  target_compile_definitions(HarunTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(HarunTest PRIVATE juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(SmashTest PRODUCT_NAME "SmashTest")
  target_sources(SmashTest PRIVATE Tests/SmashTest.cpp)
  target_include_directories(SmashTest PRIVATE Source/Common Source/Smash)
  target_compile_definitions(SmashTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(SmashTest PRIVATE juce::juce_dsp juce::juce_audio_formats PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(LicenseTest PRODUCT_NAME "LicenseTest")
  target_sources(LicenseTest PRIVATE Tests/LicenseTest.cpp Source/Common/License/LicenseClient.cpp)
  target_include_directories(LicenseTest PRIVATE Source/Common/License)
  # Linux only: JUCE's built-in socket HTTP garbles a JSON POST body, so the test uses libcurl there.
  # Windows (WinINet) and macOS (NSURLSession) use the system's HTTP stack.
  if(UNIX AND NOT APPLE)
    find_package(CURL QUIET)
  endif()
  if(CURL_FOUND)
    target_compile_definitions(LicenseTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=1)
    target_link_libraries(LicenseTest PRIVATE CURL::libcurl)
  else()
    target_compile_definitions(LicenseTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  endif()
  target_link_libraries(LicenseTest PRIVATE fatboard_ed25519 juce::juce_core juce::juce_events PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(FunkeTest PRODUCT_NAME "FunkeTest")
  target_sources(FunkeTest PRIVATE Tests/FunkeTest.cpp)
  target_include_directories(FunkeTest PRIVATE Source/Funke)
  target_compile_definitions(FunkeTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(FunkeTest PRIVATE juce::juce_audio_basics PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(SamtTest PRODUCT_NAME "SamtTest")
  target_sources(SamtTest PRIVATE Tests/SamtTest.cpp)
  target_include_directories(SamtTest PRIVATE Source/Samt)
  target_compile_definitions(SamtTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(SamtTest PRIVATE juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(DigTest PRODUCT_NAME "DigTest")
  target_sources(DigTest PRIVATE Tests/DigTest.cpp)
  target_include_directories(DigTest PRIVATE Source/Dig)
  target_compile_definitions(DigTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(DigTest PRIVATE juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(SogTest PRODUCT_NAME "SogTest")
  target_sources(SogTest PRIVATE Tests/SogTest.cpp)
  target_include_directories(SogTest PRIVATE Source/Sog)
  target_compile_definitions(SogTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(SogTest PRIVATE juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

  juce_add_console_app(CurveTest PRODUCT_NAME "CurveTest")
  target_sources(CurveTest PRIVATE Tests/CurveTest.cpp)
  target_include_directories(CurveTest PRIVATE Source/Common)
  target_compile_definitions(CurveTest PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(CurveTest PRIVATE juce::juce_dsp PUBLIC juce::juce_recommended_config_flags)

  # plain C++, no JUCE
  foreach(t Platz Biss Echo Zwilling Glut Ton DeEss Verb Limit Shot Eq Comp Multi Loud)
    add_executable(${t}Test Tests/${t}Test.cpp)
    target_include_directories(${t}Test PRIVATE Source/${t})
    set_target_properties(${t}Test PROPERTIES CXX_STANDARD 17)
  endforeach()
  add_executable(SpaceTest Tests/SpaceTest.cpp)
  target_include_directories(SpaceTest PRIVATE Source/Verb)
  set_target_properties(SpaceTest PROPERTIES CXX_STANDARD 17)
  add_executable(PinselAlignTest Tests/PinselAlignTest.cpp)
  target_include_directories(PinselAlignTest PRIVATE Source/Pinsel)
  set_target_properties(PinselAlignTest PROPERTIES CXX_STANDARD 17)
  juce_add_console_app(HarmonyHostTest PRODUCT_NAME "HarmonyHostTest")
  target_sources(HarmonyHostTest PRIVATE Tests/HarmonyHostTest.cpp ${FATBOARD_COMMON_SOURCES})
  fatboard_configure(HarmonyHostTest)
  target_include_directories(HarmonyHostTest PRIVATE Source/Harmony)
  target_compile_definitions(HarmonyHostTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  juce_add_console_app(RummeloHostTest PRODUCT_NAME "RummeloHostTest")
  target_sources(RummeloHostTest PRIVATE Tests/RummeloHostTest.cpp ${FATBOARD_COMMON_SOURCES})
  fatboard_configure(RummeloHostTest)
  target_include_directories(RummeloHostTest PRIVATE Source/Rummelo Source/Harmony)
  target_compile_definitions(RummeloHostTest PRIVATE JUCE_MODAL_LOOPS_PERMITTED=1)
  add_executable(RummeloTest Tests/RummeloTest.cpp)
  target_include_directories(RummeloTest PRIVATE Source/Rummelo Source/Harmony)
  set_target_properties(RummeloTest PROPERTIES CXX_STANDARD 17)
  add_executable(HarmonyTest Tests/HarmonyTest.cpp)
  target_include_directories(HarmonyTest PRIVATE Source/Harmony)
  set_target_properties(HarmonyTest PROPERTIES CXX_STANDARD 17)
  add_executable(PinselTest Tests/PinselTest.cpp)
  target_include_directories(PinselTest PRIVATE Source/Pinsel Source/Echo Source/Verb)
  set_target_properties(PinselTest PROPERTIES CXX_STANDARD 17)

endif()
