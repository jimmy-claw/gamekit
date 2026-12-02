{
  description = "Logos Arcade: pure-QML Basecamp view over the arcade_core module";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # The core this view was built and tested with (a path: input can't be fetched by CI).
    arcade_core.url = "github:vpavlin/gamekit/4aef96b471c31e16b35d883d3fa75d27a05f5b2b?dir=arcade/core";
    arcade_core.inputs.logos-module-builder.follows = "logos-module-builder";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
