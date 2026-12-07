#!/bin/bash
# winget-manifests.sh <version> <outdir>: writes the winget manifests for a
# published TrackDeck release (package Khoshekh.TrackDeck) into
# <outdir>/manifests/k/Khoshekh/TrackDeck/<version>, using the installer's
# checksum from the release. Needs gh (GH_TOKEN on CI).
set -euo pipefail
version=$1
out=$2/manifests/k/Khoshekh/TrackDeck/${version}
repo=khoshekh-dj/trackdeck
tag=trackdeck-v${version}
setup=TrackDeck-${version}-Windows-x64-Setup.exe
sha=$(gh release download "${tag}" -R "${repo}" -p "${setup}.sha256" -O - | awk '{print toupper($1)}')
[[ ${sha} =~ ^[0-9A-F]{64}$ ]] || { echo "bad checksum for ${setup}: '${sha}'" >&2; exit 1; }
date=$(gh release view "${tag}" -R "${repo}" --json publishedAt -q '.publishedAt' | cut -c1-10)
schema=1.10.0
id=Khoshekh.TrackDeck
mkdir -p "${out}"

cat > "${out}/${id}.yaml" <<YAML
# yaml-language-server: \$schema=https://aka.ms/winget-manifest.version.${schema}.schema.json

PackageIdentifier: ${id}
PackageVersion: ${version}
DefaultLocale: en-US
ManifestType: version
ManifestVersion: ${schema}
YAML

cat > "${out}/${id}.installer.yaml" <<YAML
# yaml-language-server: \$schema=https://aka.ms/winget-manifest.installer.${schema}.schema.json

PackageIdentifier: ${id}
PackageVersion: ${version}
MinimumOSVersion: 10.0.0.0
InstallerType: inno
Scope: user
InstallModes:
- interactive
- silent
- silentWithProgress
InstallerSwitches:
  Custom: /CURRENTUSER
UpgradeBehavior: install
FileExtensions:
- aac
- aif
- aiff
- flac
- m3u
- m3u8
- m4a
- mp3
- ogg
- opus
- wav
- wma
- wv
ProductCode: '{6E4B1C2A-8F3D-4A57-9B0E-3D7C51A2F9B4}_is1'
ReleaseDate: ${date}
Installers:
- Architecture: x64
  InstallerUrl: https://github.com/${repo}/releases/download/${tag}/${setup}
  InstallerSha256: ${sha}
ManifestType: installer
ManifestVersion: ${schema}
YAML

cat > "${out}/${id}.locale.en-US.yaml" <<YAML
# yaml-language-server: \$schema=https://aka.ms/winget-manifest.defaultLocale.${schema}.schema.json

PackageIdentifier: ${id}
PackageVersion: ${version}
PackageLocale: en-US
Publisher: Khoshekh
PublisherUrl: https://github.com/khoshekh-dj
PublisherSupportUrl: https://github.com/${repo}/issues
Author: Khoshekh
PackageName: TrackDeck
PackageUrl: https://khoshekh-dj.github.io/trackdeck/
License: GPL-3.0
LicenseUrl: https://github.com/${repo}/blob/main/LICENSE.GPL3
ShortDescription: A music player for DJs, with an RGB waveform, a live spectrum visualiser and BPM detection.
Description: |-
  TrackDeck is a music player for DJs. It shows the waveform in colour and a live
  spectrum, detects the BPM of untagged tracks, and lays the playlist out in columns
  from your tags (artist, title, BPM, key, label, genre), sortable in Camelot order.
  It has a tag editor for several tracks at once and a choice of skins. Based on
  Nulloy.
Moniker: trackdeck
Tags:
- audio-player
- bpm
- dj
- music
- music-player
- waveform
ReleaseNotesUrl: https://github.com/${repo}/releases/tag/${tag}
ManifestType: defaultLocale
ManifestVersion: ${schema}
YAML
echo "${out}"
