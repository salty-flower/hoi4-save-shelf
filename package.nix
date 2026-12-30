{
  minhook,
  callPackage,
  runCommand,
  fetchurl,
  zip,
  unzip,
}:
let
  version = "0.3.0";
  binaries = callPackage ./binaries.nix { inherit version minhook; };
  loader = fetchurl {
    url = "https://github.com/nsYW/HOI4-Perf-Accelerator/releases/download/v1.2.5/HOI4-Perf-Accelerator-win64.zip";
    hash = "sha256-bHN24dMVRgyU+s99mezkCFhlxvW/hIR7R/dkLX+0dRQ=";
  };
in
runCommand "hoi4-save-shelf-release-${version}"
  {
    nativeBuildInputs = [
      zip
      unzip
    ];
    passthru = { inherit binaries version; };
  }
  ''
    mkdir -p payload/optional-loader "$out"/{workshop,release}
    cp -r ${binaries}/{licenses,plugins} payload/
    chmod -R u+w payload
    cp -r ${binaries}/tests "$out/"
    cp ${./config/hoi4_shelf.toml} payload/plugins/hoi4_shelf.toml
    companion() {
      mkdir -p "payload/optional-$1/mod"
      cp -r "$2" "payload/optional-$1/mod/shelf_$1"
      cp "$2/descriptor.mod" "payload/optional-$1/mod/shelf_$1.mod"
      chmod u+w "payload/optional-$1/mod/shelf_$1.mod"
      printf '\npath="mod/shelf_%s"\n' "$1" >> "payload/optional-$1/mod/shelf_$1.mod"
    }
    companion events ${./events-mod}
    unzip -p ${loader} version.dll > payload/optional-loader/version.dll
    unzip -p ${loader} LICENSE > payload/licenses/loader.txt
    echo '68387a178e35b864e07dd37cb829927716f74e5e9dc3f3df349fe61598670c35  payload/optional-loader/version.dll' | sha256sum -c -
    cp ${./LICENSE} payload/licenses/Apache-2.0.txt
    cp ${./THIRD_PARTY_NOTICES.md} payload/licenses/THIRD_PARTY_NOTICES.md
    cp ${./docs/installation.md} payload/INSTALL.md
    cp ${./docs/installation.zh-CN.md} payload/INSTALL.zh-CN.md
    chmod -R u+w payload
    find payload -type f -exec touch -d '2000-01-01 UTC' {} +
    name=HOI4-Save-Shelf-v${version}-win64.zip
    (cd payload && find . -type f | LC_ALL=C sort | zip -q -X "$out/release/$name" -@)
    (cd "$out/release" && sha256sum "$name" > SHA256SUMS)
    cp "$out/release/$name" "$out/workshop/"
    cp ${./workshop/thumbnail.png} "$out/workshop/thumbnail.png"
    substitute ${./workshop/descriptor.mod} "$out/workshop/descriptor.mod" --replace-fail '@version@' '${version}'
  ''
