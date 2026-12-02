{
  description = "Logos Arcade: pure-QML Basecamp view over the arcade_core module";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # The core this view was built and tested with (a path: input can't be fetched by CI).
    arcade_core.url = "github:vpavlin/gamekit/07f018fd29d0c868a4a3534b7a951337a49f91d0?dir=arcade/core";
    arcade_core.inputs.logos-module-builder.follows = "logos-module-builder";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
