{
  description = "arcade_core: the Logos Arcade engine (game directory + leaderboards checked by WASM verifiers)";

  inputs = {
    # Basecamp 0.3.x: builder 0.3.1 (release tag).
    logos-module-builder.url = "github:logos-co/logos-module-builder/0.3.1";
    # Delivery 0.4 or newer is required: 0.3 has the fleet's old keys and another RLN registry, so a
    # membership there can't send. It brings rln_module. Both are called by name.
    delivery_module.url = "github:logos-co/logos-delivery-module/v0.4.0";
    rln_module.follows = "delivery_module/rln_module";
  };

  outputs = inputs@{ logos-module-builder, ... }:
    logos-module-builder.lib.mkLogosModule {
      src = ./.;
      configFile = ./metadata.json;
      flakeInputs = inputs;
    };
}
