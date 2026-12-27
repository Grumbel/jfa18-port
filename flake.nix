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
      jane-fa18 = pkgs.writeShellApplication {
        name = "jane-fa18";
        runtimeInputs = [ pkgs.wineWow64Packages.stable pkgs.util-linux pkgs.coreutils ];
        runtimeEnv = {
          FA18_DATA = "${data}";
          FA18_REG = "${./nix/fa18.reg}";
        };
        # FA18_DATA and FA18_REG come from runtimeEnv.
        excludeShellChecks = [ "SC2154" ];
        text = builtins.readFile ./nix/run.sh;
        meta = {
          description = "Launch Jane's F/A-18 1.01F under Wine";
          license = pkgs.lib.licenses.unfree;
          platforms = [ "x86_64-linux" ];
        };
      };
    in {
      packages.${system} = {
        default = jane-fa18;
        inherit jane-fa18;
        jane-fa18-data = data;
      };

      devShells.${system}.default = pkgs.mkShell {
        packages = [
          pkgs.wineWow64Packages.stable
          pkgs.unshield
          pkgs.p7zip
          pkgs.unzip
          pkgs.python3
        ];
      };
    };
}
