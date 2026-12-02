{
  description = "Bubble: pure-QML Basecamp view over the bubble_core module";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # The core this view was built and tested with (a path: input can't be fetched by CI).
    bubble_core.url = "github:vpavlin/gamekit/b52a3c8c52aecba6acb38fddfcb68e4a8dc23d21?dir=games/bubble/core";
    bubble_core.inputs.logos-module-builder.follows = "logos-module-builder";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
