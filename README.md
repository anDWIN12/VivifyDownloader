# Vivify Bundle Downloader

A lightweight Windows tool for downloading Vivify bundles from the [TotalBS Repository](https://repo.totalbs.dev) for Beat Saber maps.

## Features

- Native Windows GUI with modern visual styles
- Automatic bundle ID detection from `Info.dat`
- Support for Unity 2019 (Beat Saber 1.29.1 and below) and Unity 2021 (Beat Saber 1.31.0+)
- Progress bar for download tracking
- Small portable executable (~2.5MB)

## Screenshot

![Vivify Bundle Downloader](screenshot.png)

## Usage

1. Click **Browse** and select your map folder (containing `Info.dat`)
2. Select the Unity version matching your Beat Saber installation
3. Click **Download Bundle**
4. The bundle will be saved as `bundleWindows2019.vivify` or `bundleWindows2021.vivify` in the map folder

## Building

### Requirements

- MinGW-w64 (GCC for Windows) **or** MSVC (Visual Studio)

### MinGW/GCC

```bash
g++ VivifyDownloader.cpp -o VivifyDownloader.exe -lole32 -lshell32 -lwinhttp -lcomctl32 -mwindows -static
```

### MSVC (Visual Studio Developer Command Prompt)

```bash
cl VivifyDownloader.cpp /EHsc /link ole32.lib shell32.lib winhttp.lib comctl32.lib user32.lib gdi32.lib
```

## How It Works

1. Reads the `Info.dat` file from the selected folder
2. Extracts the bundle ID from the `_assetBundle` section (`_windows2019` or `_windows2021`)
3. Queries the TotalBS API: `https://repo.totalbs.dev/api/v1/bundles/{id}`
4. Downloads the bundle from the returned `downloadUrl`
5. Saves it to the map folder

## Disclaimer

This software is provided for **legitimate use only** with legally obtained copies of Beat Saber and user-created content.

The author(s) of this software:
- Do not condone, support, or encourage piracy in any form
- Are not responsible for any misuse of this software
- Provide this tool "as is" without any warranties or guarantees
- Bear no liability for how users choose to use this software

By using this software, you agree that you are solely responsible for ensuring your use complies with all applicable laws and the terms of service of any platforms or content you interact with.

**If you do not own a legitimate copy of Beat Saber, do not use this software.**

## License

MIT License - See [LICENSE](LICENSE) for details.
