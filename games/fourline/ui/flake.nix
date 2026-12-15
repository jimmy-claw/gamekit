{
  description = "Fourline: pure-QML Basecamp view over the fourline_core module";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # The core this view was built and tested with. While the branch is unpushed the core is a
    # local path; point this at vpavlin/gamekit@<commit>?dir=games/fourline/core once merged.
    fourline_core.url = "github:jimmy-claw/gamekit/ea2aa2ce030f34e5036ca6ede74e307fec81b5c3?dir=games/fourline/core";
    fourline_core.inputs.logos-module-builder.follows = "logos-module-builder";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
