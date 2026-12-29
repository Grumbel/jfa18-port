# SPDX-FileCopyrightText: Ingo Ruhnke <grumbel@gmail.com>

{
  description = "Jane's F/A-18 1.01F under Wine";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  # The dumps sit next to this repo and are not part of it. Paths are
  # absolute: a relative path input is resolved from the flake's copy in
  # the Nix store, which cannot see ../. The disc zip holds an Alcohol
  # 120% MDF, not an ISO. The patch zip's updater is a WinZip
  # self-extractor, and its no-CD F18.exe replaces the SafeDisc stub,
  # which Wine cannot run. InstallShield setup.exe is not run.
  inputs.disc = {
    url = "path:/home/ingo/projects/jane-fa18/trunk/Janes-Combat-Simulations-FA-18-Simulator_Win_EN_ISO-Version.zip";
    flake = false;
  };
  inputs.patch = {
    url = "path:/home/ingo/projects/jane-fa18/trunk/Janes-Combat-Simulations-FA-18-Simulator_Patch_Win_EN.zip";
    flake = false;
  };

  outputs = { self, nixpkgs, disc, patch }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs {
        inherit system;
        config.allowUnfree = true;
      };
      data = pkgs.stdenvNoCC.mkDerivation {
        pname = "jane-fa18-data";
        version = "1.01F";
        strictDeps = true;
        dontUnpack = true;
        nativeBuildInputs = [ pkgs.unzip pkgs.p7zip pkgs.unshield pkgs.python3 ];
        discZip = "${disc}";
        patchZip = "${patch}";
        mdf2iso = ./nix/mdf2iso.py;
        installPhase = ''
          bash ${./nix/assemble.sh}
        '';
        meta = {
          description = "Jane's F/A-18 1.01F files assembled from the disc image and patch";
          license = pkgs.lib.licenses.unfree;
          platforms = [ "x86_64-linux" ];
        };
      };
      # Only the 32-bit ddraw.dll is built from the patched source. The rest
      # is the stock Wine from the binary cache. Clearing the "Wine builtin
      # DLL" marker lets Wine load it from the game directory as native.
      ddraw = pkgs.wineWow64Packages.stable.overrideAttrs (old: {
        pname = "jane-fa18-ddraw";
        patches = (old.patches or [ ]) ++ [ ./nix/ddraw-clipper-window.patch ];
        outputs = [ "out" ];
        buildPhase = ''
          make -j$NIX_BUILD_CORES dlls/ddraw/i386-windows/ddraw.dll
        '';
        installPhase = ''
          install -Dm644 dlls/ddraw/i386-windows/ddraw.dll $out/ddraw.dll
          printf '%-32s' "" | tr ' ' '\0' | dd of=$out/ddraw.dll bs=1 seek=64 conv=notrunc
        '';
        dontFixup = true;
        doCheck = false;
        doInstallCheck = false;
      });
      jane-fa18 = pkgs.writeShellApplication {
        name = "jane-fa18";
        # Gamescope scales the virtual desktop. The game window is one host
        # pixel per game pixel, and the menus are 640x480.
        runtimeInputs = [
          pkgs.wineWow64Packages.stable
          pkgs.gamescope
          pkgs.util-linux
          pkgs.coreutils
        ];
        runtimeEnv = {
          FA18_DATA = "${data}";
          FA18_DDRAW = "${ddraw}/ddraw.dll";
          FA18_REG = "${./nix/fa18.reg}";
        };
        # FA18_DATA, FA18_DDRAW and FA18_REG come from runtimeEnv.
        excludeShellChecks = [ "SC2154" ];
        text = builtins.readFile ./nix/run.sh;
        meta = {
          description = "Launch Jane's F/A-18 1.01F under Wine";
          license = pkgs.lib.licenses.unfree;
          platforms = [ "x86_64-linux" ];
        };
      };
      fa18view = pkgs.stdenv.mkDerivation {
        pname = "fa18view";
        version = "0.1.0";
        src = ./.;
        strictDeps = true;
        nativeBuildInputs = [ pkgs.pkg-config ];
        buildInputs = [ pkgs.sdl3 pkgs.libepoxy ];
        buildPhase = ''
          gcc -O2 -Wall -Wextra -o fa18view \
            src/view/dcl.c src/view/mission.c src/view/tdg.c src/view/terrain.c src/view/world.c src/view/image.c src/view/glview.c src/view/main.c \
            $(pkg-config --cflags --libs sdl3 epoxy) -lm
        '';
        installPhase = ''
          mkdir -p $out/bin
          cp fa18view $out/bin/
        '';
        meta = {
          description = "Viewer for Jane's F/A-18 .3dg meshes and pictures";
          license = pkgs.lib.licenses.gpl3Plus;
          platforms = [ "x86_64-linux" ];
        };
      };
    in {
      packages.${system} = {
        default = jane-fa18;
        inherit jane-fa18 fa18view;
        jane-fa18-data = data;
        jane-fa18-ddraw = ddraw;
      };

      devShells.${system}.default = pkgs.mkShell {
        packages = [
          pkgs.wineWow64Packages.stable
          pkgs.unshield
          pkgs.p7zip
          pkgs.unzip
          pkgs.python3
          pkgs.gcc
          pkgs.pkg-config
          pkgs.sdl3
          pkgs.libepoxy
        ];
      };
    };
}
