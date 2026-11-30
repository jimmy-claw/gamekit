{
  description = "Grassroots: pure-QML Basecamp view over the grassroots_core module";

  inputs = {
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # The core this view was built and tested with (a path: input can't be fetched by CI).
    grassroots_core.url = "github:vpavlin/gamekit/0a5c15eb8e416a7373f5e29f9d6eb4299c490e64?dir=games/grassroots/core";
    grassroots_core.inputs.logos-module-builder.follows = "logos-module-builder";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosQmlModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
