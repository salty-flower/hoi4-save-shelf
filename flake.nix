{
  description = "HOI4 Save Shelf";
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
    minhook-src = {
      url = "github:TsudaKageyu/minhook/v1.3.4";
      flake = false;
    };
  };
  outputs =
    { nixpkgs, minhook-src, ... }:
    let
      pkgs = nixpkgs.legacyPackages.x86_64-linux;
      shelf = pkgs.callPackage ./package.nix { minhook = minhook-src; };
    in
    {
      packages.x86_64-linux = {
        default = shelf;
        hoi4-save-shelf = shelf;
        binaries = shelf.binaries;
      };
    };
}
