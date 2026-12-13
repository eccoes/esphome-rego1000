"""Check read-only entity contract and generate CI builds using local files."""
import json
import pathlib
import sys
import re
import yaml

ROOT = pathlib.Path(__file__).resolve().parents[1]
EXAMPLE = ROOT / "bosch-3500.example.yaml"
CONTRACT = ROOT / "tests/bosch-entity-contract.json"

class Loader(yaml.SafeLoader):
    pass

Loader.add_constructor("!secret", lambda loader, node: {"secret": loader.construct_scalar(node)})

def require(condition, message):
    if not condition:
        raise SystemExit(message)

def main():
    original = EXAMPLE.read_text(encoding="utf-8")
    config = yaml.load(original, Loader=Loader)
    remote = config["packages"]["bosch_3500"]
    external = config["external_components"][0]["source"]
    require("ref" in remote and "ref" in external, "Both Git refs must be present; external_components ref belongs under source")
    require("ref" not in config["external_components"][0], "external_components ref must be nested under source")
    require(remote["url"] == external["url"] and remote["ref"] == external["ref"], "Git refs/URLs differ")
    contract = json.loads(CONTRACT.read_text(encoding="utf-8"))
    require(config["esphome"]["name"] == contract["device"], "Device identity changed")
    require(config["api"]["encryption"]["key"] == {"secret": "bosch_api_key"}, "API encryption missing")
    require(str(config["api"].get("reboot_timeout")) in ("0s", "0"), "api reboot_timeout must be 0s (no reboot while Home Assistant is down)")
    ota = config["ota"]
    require(len(ota) == 1 and ota[0]["platform"] == "esphome" and "encryption" in ota[0] and ota[0]["encryption"] in (None, {}) and "password" not in ota[0], "OTA must require encryption inherited from API")
    require("auth" in config["web_server"], "Web authentication missing")
    standard = remote["files"]
    energy = "packages/bosch-3500/energy.yaml"
    require(energy not in standard, "Experimental energy enabled by default")
    probe = "packages/bosch-3500/v5-probe.yaml"
    require(probe not in standard, "V5 probe registers enabled by default")
    require(len(standard) == len(set(standard)), "Duplicate package")
    room = "packages/bosch-3500/room-control.yaml"
    influence = "packages/bosch-3500/room-influence-control.yaml"
    hot_water = "packages/bosch-3500/hot-water-control.yaml"
    curve = "packages/bosch-3500/heating-curve-control.yaml"
    require(curve not in standard, "Heating curve control (writes pump settings) must remain opt-in")
    require("packages/bosch-3500/heating-curve.yaml" in standard, "Heating curve control needs the read-only heating-curve.yaml")
    require(hot_water not in standard, "Hot water control (writes pump settings) must remain opt-in")
    require(influence not in standard, "Room influence control (writes a pump setting) must remain opt-in")
    require(room not in standard, "Room control must remain opt-in")
    all_paths = standard + [energy, probe]
    require(set(all_paths + [room, influence, hot_water, curve]) == {str(path.relative_to(ROOT)) for path in (ROOT / "packages/bosch-3500").glob("*.yaml")}, "Package missing from test")
    room_data = yaml.safe_load((ROOT / room).read_text(encoding="utf-8"))
    require(room_data["substitutions"]["bosch_room_enable_writes"] == "false", "Room writes must default to disabled")
    require(room_data["climate"][0]["redundant_room_sensor"]["ack_variable"] == "$GT5_KVITTERAD", "Unexpected room acknowledgement register")
    require(room_data["substitutions"]["bosch_room_fallback"] == "neutral_setpoint", "Room fallback must default to neutral setpoint (no register writes)")
    actual, variables = {}, {}
    polled, ids = set(), set()
    for path in all_paths:
        data = yaml.safe_load((ROOT / path).read_text(encoding="utf-8"))
        variables.update(data.get("substitutions", {}))
        require(not (set(data) - {"substitutions", "sensor", "binary_sensor", "esp32", "ethernet", "canbus", "logger", "web_server"}), f"Unexpected root component: {path}")
        for domain in ("sensor", "binary_sensor"):
            for e in data.get(domain, []):
                name = e["name"]
                key = (domain, name)
                require(key not in actual, f"Duplicate entity {key}")
                require(e["platform"] in (("rego1000", "template", "uptime") if domain == "sensor" else ("rego1000", "template")), f"Unexpected platform: {name}")
                require(not any(k.startswith("on_") for k in e), f"Unexpected automation: {name}")
                if "id" in e:
                    require(e["id"] not in ids, f"Duplicate ID: {e['id']}")
                    ids.add(e["id"])
                if e["platform"] == "rego1000":
                    require(len([k for k in ("rego_variable", "rego_listen_can_id") if k in e]) == 1, f"Invalid CAN source: {name}")
                    poll = e.get("poll_interval", "10s")
                    seconds = int(poll[:-3]) * 60 if poll.endswith("min") else int(poll[:-1])
                    timeout = "90s" if domain == "binary_sensor" else f"{3 * seconds}s"
                    require({"timeout": timeout} in e.get("filters", []), f"Missing or incorrect timeout: {name}")
                    if "rego_variable" in e:
                        require(e["rego_variable"] not in polled, f"Duplicate polling: {name}")
                        polled.add(e["rego_variable"])
                actual[key] = {"domain": domain, **{k: e.get(k) for k in ("name", "platform", "rego_variable", "rego_listen_can_id", "unit_of_measurement", "value_factor")}}
    require(all(v.lstrip("$") in variables for v in polled), "Undefined polled variable")
    for entity in contract["entities"]:
        key = (entity["domain"], entity["name"])
        require(actual.get(key) == entity, f"Existing entity missing or changed: {key}")
    require(("sensor", "Rego uptime") in actual and ("binary_sensor", "Rego CAN data OK") in actual, "Communication diagnostics missing")
    print(f"PASS: {len(contract['entities'])} existing identities protected, {len(actual)} total entities, {len(polled)} unique polled registers")
    if "--generate" in sys.argv:
        for suffix, paths in (("standard", standard), ("energy", all_paths), ("room", standard + [room, influence, hot_water, curve])):
            local_packages = "packages:\n" + "".join(f"  package_{i}: !include {path}\n" for i, path in enumerate(paths))
            local_external = "external_components:\n  - source:\n      type: local\n      path: components\n    components: [rego1000]\n"
            local = re.sub(r"(?ms)^packages:\n.*?(?=^external_components:)", lambda _: local_packages + "\n", original)
            local = re.sub(r"(?ms)^external_components:\n.*?(?=^api:)", lambda _: local_external + "\n", local)
            if suffix == "room":
                # Compile-only sources; no real temperature or CAN writes.
                local += "\nsensor:\n  - platform: template\n    id: room_sensor_primary\n    update_interval: never\n  - platform: template\n    id: room_sensor_backup\n    update_interval: never\n"
            target = ROOT / f"bosch-ci-{suffix}.yaml"
            target.write_text(local, encoding="utf-8")
            print(f"Generated {target.name}")

if __name__ == "__main__":
    main()
