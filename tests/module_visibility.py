import json
from pathlib import Path
import re
import shlex
import subprocess
import sys
import tempfile

SOURCE = Path(__file__).resolve().parent.parent / "src"
EXPORTED = Path(__file__).resolve().parent / "exported_detail.txt"


def compile_command(build):
    entries = json.loads((build / "compile_commands.json").read_text())
    entry = next(item for item in entries if Path(item["file"]).name == "public_api_test.cpp")
    arguments = entry.get("arguments") or shlex.split(entry["command"])
    result = []
    index = 0
    while index < len(arguments):
        argument = arguments[index]
        if argument in ("-o", "-MF", "-MT", "-MQ"):
            index += 2
            continue
        if argument in ("-c", "-MD", "-MMD") or argument == entry["file"] or argument.startswith("-fdeps-"):
            index += 1
            continue
        result.append(argument)
        index += 1
    return entry["directory"], result + ["-fsyntax-only"]


def exported_name(declaration):
    declaration = re.sub(r"^export\s+", "", declaration)
    if declaration.startswith("template"):
        depth = 0
        for index, character in enumerate(declaration):
            depth += {"<": 1, ">": -1}.get(character, 0)
            if character == ">" and depth == 0:
                break
        else:
            return None
        declaration = re.sub(r"^\s*(requires\s*\(.*?\)\s*)?", "", declaration[index + 1 :])
    found = re.match(r"(?:struct|class|enum class|enum|union|using|concept)\s+(\w+)", declaration)
    if not found:
        found = re.match(r"(?:\[\[[\w:]+\]\]\s*)?(?:(?:inline|constexpr|consteval|static|thread_local)\s+)*[\w:<>,\s*&]+?[\s*&](\w+)\s*[(={;\[]", declaration)
    return found.group(1) if found else None


def exported_detail():
    names = set()
    for path in sorted(SOURCE.rglob("*.cppm")):
        layer = path.relative_to(SOURCE).parts[0]
        lines = path.read_text().split("\n")
        depth = 0
        detail_depth = None
        for index, line in enumerate(lines):
            text = line.strip()
            if detail_depth is None and re.match(r"(export\s+)?namespace\s+(aqr::)?detail\b", text):
                detail_depth = depth
            elif detail_depth is not None and depth == detail_depth + 1 and text.startswith("export "):
                following = index
                while not (name := exported_name(text)) and following - index < 4:
                    following += 1
                    text += " " + lines[following].strip()
                if not name:
                    raise RuntimeError(f"Cannot name the exported declaration in {path}:{index + 1}")
                names.add(f"{layer} {name}")
            depth += line.count("{") - line.count("}")
            if detail_depth is not None and depth <= detail_depth:
                detail_depth = None
    return names


def check_exported_detail():
    expected = {line for line in EXPORTED.read_text().splitlines() if line}
    found = exported_detail()
    if found != expected:
        added = "\n".join(sorted(found - expected))
        removed = "\n".join(sorted(expected - found))
        raise RuntimeError(f"The exported aqr::detail declarations differ from {EXPORTED.name}.\nNot listed:\n{added}\nNo longer exported:\n{removed}")


def main():
    build = Path(sys.argv[1]).resolve()
    check_exported_detail()
    directory, command = compile_command(build)
    hidden = (
        ("core", "signal_state_base"),
        ("platform", "window_placement"),
        ("text", "bidi_levels"),
        ("image", "animation_frames"),
        ("gfx", "canvas_access"),
        ("gui", "modal_file_dialog"),
        ("widgets", "layout_child_access"),
        ("widgets", "placement_kind"),
        ("controls", "color_editor_node"),
    )
    with tempfile.TemporaryDirectory(prefix="aqr-module-visibility-") as temporary:
        source = Path(temporary) / "visibility.cpp"
        for index, argument in enumerate(command):
            if not argument.startswith("-fmodule-mapper="):
                continue
            # GCC module maps contain only direct imports.
            mappings = {}
            for path in (build / "src").rglob("*.cppm.o.modmap"):
                for line in path.read_text().splitlines():
                    if line and not line.startswith("$"):
                        mappings[line.split()[0]] = line
            original = Path(directory) / argument.split("=", 1)[1]
            for line in original.read_text().splitlines():
                if line and not line.startswith("$"):
                    mappings[line.split()[0]] = line
            mapper = Path(temporary) / "modules.map"
            mapper.write_text("$root .\n" + "\n".join(mappings.values()) + "\n")
            command[index] = "-fmodule-mapper=" + str(mapper)

        def check(module, statement, succeeds):
            source.write_text(f"import std;\nimport {module};\nint main() {{ {statement} }}\n")
            result = subprocess.run(command + [str(source)], cwd=directory, text=True, capture_output=True)
            if (result.returncode == 0) != succeeds:
                expectation = "succeed" if succeeds else "fail"
                raise RuntimeError(f"The {module} visibility check must {expectation}.\n{result.stdout}{result.stderr}")

        check("aqr", "", True)
        for layer, name in hidden:
            statement = f"using hidden = aqr::detail::{name};"
            check("aqr." + layer, "", True)
            check("aqr." + layer, statement, False)
            check("aqr", statement, False)
    print("Modules export only the listed aqr::detail declarations.")


if __name__ == "__main__":
    main()
