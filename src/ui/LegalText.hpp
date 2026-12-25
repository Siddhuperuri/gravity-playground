#pragma once

namespace gravity {

// Raise it when either text changes in meaning: everybody is then asked again.
inline constexpr int kLegalVersion = 1;

inline constexpr const char* kPrivacyPolicy =
    "Gravity Playground runs entirely on your computer. It has no account, no telemetry, no analytics, no advertising and "
    "no automatic updates, and it never connects to the internet by itself.\n\n"
    "What it stores, and where\n"
    "- Scenes, pictures, videos and exports: only where you choose to save them.\n"
    "- Settings, the list of recent projects, the automatic backup of the open scene and baked simulations: in the folder "
    "%APPDATA%\\GravityPlayground. Uninstalling leaves that folder in place; delete it to remove everything.\n\n"
    "Other programs\n"
    "- If you render a video or make a .blend file, it starts FFmpeg or Blender on this computer with the files you asked "
    "for. Those programs have their own privacy terms.\n"
    "- The button that gets FFmpeg opens its download page in your web browser, and only when you press it.\n\n"
    "Because nothing is collected, there is nothing to share, sell or hand over.";

inline constexpr const char* kTermsOfService =
    "Gravity Playground is a tool for learning, exploring and making pictures.\n\n"
    "Accuracy\n"
    "It simulates Newtonian gravity in three dimensions, with simplified models for effects such as gravitational waves, "
    "lensing and collisions. Objects are labelled Physical, Approx or Visual to say how far to trust them. Do not use the "
    "results for navigation, engineering, safety or any decision where an error could cause harm.\n\n"
    "Your work\n"
    "The scenes, pictures, videos and files you make are yours. Pictures and exports that show one of the supplied 3D "
    "models must follow that model's licence: most are from NASA, the black hole is CC BY 4.0, Comet 67P is "
    "CC BY-NC 4.0, which rules out commercial use, and BP Tauri states no licence. ATTRIBUTION.md names the authors, and so "
    "does the Library when you right-click an object.\n\n"
    "No warranty\n"
    "The program is provided as it is, without warranty of any kind, and its authors are not liable for damage or lost "
    "data that results from using it. Save your work.\n\n"
    "The libraries it is built with have their own licences, listed in THIRD_PARTY_LICENSES.txt.";

}
