{ pkgs ? import <nixpkgs> { } }:
pkgs.mkShellNoCC {
  packages = with pkgs; [
    gnumake python3 nodejs git curl jq unzip cacert cargo rustc gcc
    cmake gcc-arm-embedded # modxo
    llvmPackages_21.clang-unwrapped llvmPackages_21.lld llvmPackages_21.llvm
  ];
}
