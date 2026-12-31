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
      text = match "SHELF_TEXT\\(([a-z][a-z0-9_]*), (\"[^\"]*\")\\)" line;
      parsed = match "SHELF_OPTION\\((bool|size_t), ([a-z][a-z0-9_]*), (true|false|[1-9][0-9]*)\\)" line;
    in
    if choices != null then
      {
        name = builtins.elemAt choices 0;
        value = [ ];
        choices = filter isString (split ", " (builtins.elemAt choices 1));
      }
    else if text != null then
      {
        name = builtins.elemAt text 0;
        value = builtins.fromJSON (builtins.elemAt text 1);
        choices = [ ];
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
  ) (filter (line: label line == null) registry);
  registry = lines (readFile ../src/settings.def);
  label = match "SHELF_LABEL\\(([a-z]+), (\"[^\"]*\")\\)";
  labels = listToAttrs (
    map (parsed: {
      name = builtins.elemAt parsed 0;
      value = builtins.fromJSON (builtins.elemAt parsed 1);
    }) (filter (parsed: parsed != null) (map label registry))
  );
  # Documented as one row. Its defaults are texts, so the row names every key.
  table = {
    name = "label_names";
    value = labels;
    choices = attrNames labels;
  };
  documented = options ++ [ table ];
  defaults = listToAttrs (map (o: { inherit (o) name value; }) documented);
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
            builtins.replaceStrings [ "[" "]" "{" "}" ] [ "[[]" "[]]" "[{]" "[}]" ] (
              if option.name == table.name then "[shelf.label_names]" else toJSON option.value
            )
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
    builtins.all checkRow documented
    && (length rows == length documented || throw "Extra option row in ${toString file}");
in
if
  length (attrNames defaults) != length documented
  || sample != { shelf = defaults; }
  || builtins.any (o: builtins.typeOf sample.shelf.${o.name} != builtins.typeOf o.value) documented
then
  throw "config/hoi4_shelf.toml must match src/settings.def: ${toJSON defaults}"
else
  builtins.all validate [
    ../docs/installation.md
    ../docs/installation.zh-CN.md
  ]
