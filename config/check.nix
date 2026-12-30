# Run without fetching nixpkgs. The same registry declares the C++ fields and parser.
let
  inherit (builtins)
    attrNames
    filter
    fromTOML
    isString
    length
    listToAttrs
    map
    match
    readFile
    split
    toJSON
    ;
  lines = text: filter (line: isString line && line != "") (split "\n" text);
  options = map (
    line:
    let
      choices = match "SHELF_CHOICES\\([A-Za-z]+, ([a-z][a-z0-9_]*), ([a-z_, ]+)\\)" line;
      parsed = match "SHELF_OPTION\\((bool|size_t), ([a-z][a-z0-9_]*), (true|false|[1-9][0-9]*)\\)" line;
    in
    if choices != null then
      {
        name = builtins.elemAt choices 0;
        value = [ ];
        choices = filter isString (split ", " (builtins.elemAt choices 1));
      }
    else if
      parsed == null
      || (
        (builtins.elemAt parsed 0 == "bool")
        != (builtins.isBool (builtins.fromJSON (builtins.elemAt parsed 2)))
      )
    then
      throw "Unrecognized settings declaration: ${line}"
    else
      {
        name = builtins.elemAt parsed 1;
        value = builtins.fromJSON (builtins.elemAt parsed 2);
        choices = [ ];
      }
  ) (lines (readFile ../src/settings.def));
  defaults = listToAttrs (map (o: { inherit (o) name value; }) options);
  sample = fromTOML (readFile ./hoi4_shelf.toml);
  validate =
    file:
    let
      parts = split "<!-- shelf-options -->" (readFile file);
      section =
        if length parts == 5 then
          builtins.elemAt parts 2
        else
          throw "Expected one settings table in ${toString file}";
      rows = builtins.genList (i: builtins.elemAt (lines section) (i + 2)) (length (lines section) - 2);
      checkRow =
        option:
        let
          pattern = "[|] `${option.name}` [|] `${
            builtins.replaceStrings [ "[" "]" ] [ "[[]" "[]]" ] (toJSON option.value)
          }` [|] [^[:space:]|][^|]+ [|]";
        in
        if
          length (
            filter (
              line:
              match pattern line != null
              && builtins.all (choice: match ".*`\"${choice}\"`.*" line != null) option.choices
            ) rows
          ) == 1
        then
          true
        else
          throw "${toString file}: document ${option.name}, its default ${toJSON option.value} meaning and every choice exactly once";
    in
    builtins.all checkRow options
    && (length rows == length options || throw "Extra option row in ${toString file}");
in
if
  length (attrNames defaults) != length options
  || sample != { shelf = defaults; }
  || builtins.any (o: builtins.typeOf sample.shelf.${o.name} != builtins.typeOf o.value) options
then
  throw "config/hoi4_shelf.toml must match src/settings.def: ${toJSON defaults}"
else
  builtins.all validate [
    ../docs/installation.md
    ../docs/installation.zh-CN.md
  ]
