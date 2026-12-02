# Build the APK on Windows

Install Git, Python 3.10+, JDK 17, and the Android SDK. In Android Studio's SDK Manager, install Android SDK Platform 36, Build-Tools 36.0.0, NDK 29.0.14206865, and CMake 3.22.1. Install Platform-Tools if you want to install the APK on a device. The first build requires internet access to download Git and Gradle dependencies.

Your original English Fallout 1 installation must contain nonempty `master.dat` and `critter.dat` files. The script reads those archives and includes supported loose patches under `data` and ACM music tracks when present. One English installation produced a manifest identical to the previous 49-file build. Other editions and the Russian localization have yet to be tested. Allow several gigabytes of free disk space on the PC and about 1 GB on the device.

Set `ANDROID_HOME` and `JAVA_HOME` to the SDK and JDK directories, or pass `-SdkDir` and `-JdkDir`. Run this command from the repository root.

~~~powershell
.\build-apk.ps1 -GameDir 'C:\Games\Fallout'
~~~

The APKs appear in `os/android/app/build/outputs/apk/standalone/debug`. Use `app-standalone-arm64-v8a-debug.apk` for most phones and `app-standalone-x86_64-debug.apk` for an x86_64 emulator. On first launch, the app verifies and extracts the game resources into its private storage. The resulting APK includes your game data and is for personal use.

## UI options

The standard build generates the mobile panels locally. It uses the same menus, control sizes, and interactions, with some differences in panel textures, fonts, and icons compared with the earlier build. If you have a local export of the previously approved UI, pass it with `-UiExportDir`. The path can point to the `mobile-ui` directory or its parent. The export must include `font.bmp`, `font-widths.txt`, and the `m02`, `m03`, `m04`, and `next` subdirectories.

~~~powershell
.\build-apk.ps1 -GameDir 'C:\Games\Fallout' -UiExportDir 'C:\Private\accepted-ui'
~~~

## Updating an existing installation

The package name, `com.alexbatalov.falloutce.standalone.debug`, matches the previous standalone build. To install an update over it, use the same signing key. If you have the original `debug.keystore`, pass its containing directory with `-SigningHome`. When you omit this flag, the build uses a local debug key in `.local/android-user`. Use the same original game files when updating. Updating an existing installation with a different game resource set has yet to be tested.

Back up your save slots before reinstalling. If Android rejects the APK because the signatures do not match, verify your backup before uninstalling the existing app.

## Troubleshooting

- If the script reports missing DAT files, pass the root of the Fallout installation containing both archives.
- If the build detects different game data already staged, use a separate checkout or remove only the generated `artifacts/packaged-assets` directory. The script reads your installation as it is.
- Use `-Offline` to rebuild without network access once the Git and Gradle dependencies have been downloaded. Pass a directory containing Git checkouts of SDL and adecode with `-DependencyCache`, and a prepared Gradle cache with `-GradleCache`.
- To select a specific Python installation, pass the full path to `python.exe` with `-Python`.
- Build intermediates go into `.local`, `artifacts`, and Gradle build directories. Git ignores these files.
