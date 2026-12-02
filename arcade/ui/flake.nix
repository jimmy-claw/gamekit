{
  description = "Logos Arcade: pure-QML Basecamp view over the arcade_core module";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # The core this view was built and tested with (a path: input can't be fetched by CI).
    arcade_core.url = "github:vpavlin/gamekit/db74ff70bd6a6393d7571887fae9dc66c811674a?dir=arcade/core";
    arcade_core.inputs.logos-module-builder.follows = "logos-module-builder";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
