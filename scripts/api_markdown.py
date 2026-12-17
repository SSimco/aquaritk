import os
from pathlib import Path, PurePosixPath
import re
import shutil
import sys
import xml.etree.ElementTree as ET

LAYERS = [
    "core",
    "a11y",
    "platform",
    "text",
    "image",
    "gfx",
    "gui",
    "layout",
    "widgets",
    "controls",
]

# docs/overrides/partials/actions.html leaves the edit button off pages with this front matter.
GENERATED = "---\ngenerated: true\n---\n\n"

MEMBER_SECTIONS = (
    ("public", "Members"),
    ("protected", "For derived classes"),
)


class Item:
    def __init__(self, element, kind, page, anchor, line):
        self.element = element
        self.kind = kind
        self.page = page
        self.anchor = anchor
        self.line = line


class Converter:
    def __init__(self, source):
        self.source = source
        self.compounds = {}
        self.links = {}
        self.pages = {}
        self.substitutions = {}

    def compound(self, refid):
        if refid not in self.compounds:
            path = self.source / f"{refid}.xml"
            self.compounds[refid] = ET.parse(path).getroot().find("compounddef") if path.exists() else None
        return self.compounds[refid]

    def collect(self):
        index = ET.parse(self.source / "index.xml").getroot()
        specializations = {}
        for entry in index.findall("compound[@kind='class']") + index.findall("compound[@kind='struct']"):
            name = entry.findtext("name")
            # A nested class of a specialization, such as `a< T >::b`, is not a specialization.
            if "<" in name and name.endswith(">"):
                specializations.setdefault(name.split("<", 1)[0].strip(), []).append(entry.get("refid"))
        added = set()
        for entry in index.findall("compound[@kind='module']"):
            module = self.compound(entry.get("refid"))
            name = module.findtext("compoundname")
            if "." not in name:
                continue
            layer = name.split(".", 1)[1]
            for inner in module.findall("innerclass") + module.findall("innerconcept"):
                compound = self.compound(inner.get("refid"))
                if compound is None or is_detail(compound.findtext("compoundname")):
                    continue
                refids = [inner.get("refid")]
                if compound.get("kind") in ("class", "struct"):
                    refids += specializations.get(compound.findtext("compoundname"), [])
                for refid in refids:
                    if refid not in added:
                        added.add(refid)
                        compound = self.compound(refid)
                        self.add(layer, compound, compound.get("kind"))
            for member in module.iter("memberdef"):
                if not is_detail(member.findtext("qualifiedname") or ""):
                    self.add(layer, member, member.get("kind"))

    def add(self, layer, element, kind):
        location = element.find("location")
        file = PurePosixPath(location.get("file"))
        page = f"{layer}/{file.stem}.md"
        name = short_name(element)
        anchor = anchor_id(name)
        item = Item(element, kind, page, anchor, int(location.get("line", 0)))
        self.pages.setdefault(page, []).append(item)
        self.links[element.get("id")] = (page, anchor)
        if kind in ("class", "struct"):
            self.add_members(element, page, name)

    def add_members(self, compound, page, prefix):
        for member in compound.iter("memberdef"):
            if member.get("prot") in ("public", "protected"):
                anchor = prefix if is_plain_field(member) else f"{prefix}.{member.findtext('name')}"
                self.links[member.get("id")] = (page, anchor_id(anchor))
        for member, _ in self.inherited_members(compound):
            anchor = prefix if is_plain_field(member) else f"{prefix}.{member.findtext('name')}"
            self.links.setdefault(member.get("id"), (page, anchor_id(anchor)))
        for inner in compound.findall("innerclass"):
            if inner.get("prot") in ("public", "protected"):
                nested = self.compound(inner.get("refid"))
                if nested is not None:
                    name = f"{prefix}.{short_name(nested)}"
                    self.links[nested.get("id")] = (page, name)
                    self.add_members(nested, page, name)

    def detail_bases(self, compound, names):
        """The `aqr::detail` classes a class derives from publicly, each with its template arguments.

        Their members are part of the class's interface, but the bases have no page of their own, so
        the class lists them as its own. `names` maps the template parameters in scope to the
        arguments the derived class passes.
        """
        for base in compound.findall("basecompoundref"):
            if base.get("prot") != "public" or not is_detail(base.text or ""):
                continue
            target = self.compound(base.get("refid")) if base.get("refid") else None
            if target is None:
                continue
            arguments = [substitute(argument, names) for argument in template_arguments(base.text)]
            parameters = template_parameters(target)
            mapping = dict(zip(parameters, arguments))
            yield target, mapping
            yield from self.detail_bases(target, mapping)

    def inherited_members(self, compound):
        """The public members of a class's detail bases, nearest base first.

        Their protected members are helpers for the library's own classes, so they stay out.
        """
        own = {member.findtext("name") for member in compound.iter("memberdef")}
        hidden = {short_name(compound)}
        result = []
        for base, mapping in self.detail_bases(compound, {}):
            hidden.add(short_name(base))
            hidden |= {short_name_of(other.text or "") for other in base.findall("basecompoundref")}
            found = set()
            for section in base.findall("sectiondef"):
                if not section.get("kind").startswith("public-"):
                    continue
                for member in section.findall("memberdef"):
                    name = member.findtext("name")
                    if name in own or name in hidden or name == "operator=":
                        continue
                    found.add(name)
                    result.append((member, mapping))
            # A nearer base hides a farther one's members with the same name.
            own |= found
        return result

    def link(self, refid, page):
        target = self.links.get(refid)
        if not target:
            return None
        path = os.path.relpath(target[0], os.path.dirname(page) or ".")
        return f"#{target[1]}" if target[0] == page else f"{path}#{target[1]}"

    def write(self, output):
        if output.exists():
            shutil.rmtree(output)
        modules = {}
        for page, items in sorted(self.pages.items()):
            items.sort(key=lambda item: item.line)
            layer, partition = page.split("/")
            modules.setdefault(layer, []).append((partition[:-3], page, items))
            path = output / page
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(GENERATED + self.render_page(page, layer, partition[:-3], items))
        unknown = set(modules) - set(LAYERS)
        if unknown:
            raise RuntimeError(f"Add the modules to LAYERS: {', '.join(sorted(unknown))}")
        self.modules = [(layer, modules[layer]) for layer in LAYERS if layer in modules]
        lines = ["# API reference", "", "The exported API of each module, one page for each partition.", ""]
        for layer, partitions in self.modules:
            lines.append(f"- [`aqr.{layer}`]({layer}/index.md): {', '.join(f'[{partition}]({page})' for partition, page, _ in partitions)}")
            module = [f"# aqr.{layer}", ""]
            for partition, page, items in partitions:
                names = ", ".join(f"[`{short_name(item.element)}`]({page.split('/')[1]}#{item.anchor})" for item in items if item.kind in ("class", "struct", "concept"))
                module.append(f"- [{partition}]({page.split('/')[1]})" + (f": {names}" if names else ""))
            (output / layer / "index.md").write_text(GENERATED + "\n".join(module) + "\n")
        (output / "index.md").write_text(GENERATED + "\n".join(lines) + "\n")

    def write_navigation(self, path, prefix):
        sections = []
        for layer, partitions in self.modules:
            pages = [f'"{prefix}/{layer}/index.md"'] + [f'{{ "{partition}" = "{prefix}/{page}" }}' for partition, page, _ in partitions]
            sections.append(f'{{ "aqr.{layer}" = [\n    {", ".join(pages)},\n  ] }}')
        path.write_text(f'[\n  "{prefix}/index.md",\n  ' + ",\n  ".join(sections) + ",\n]\n")

    def render_page(self, page, layer, partition, items):
        out = [f"# {partition}", "", f"Module `aqr.{layer}`, in `src/{layer}/{partition}.cppm`.", ""]
        functions = [item for item in items if item.kind not in ("class", "struct", "concept")]
        for item in items:
            if item.kind in ("class", "struct"):
                self.render_class(out, page, item.element, 2, item.anchor)
            elif item.kind == "concept":
                self.render_concept(out, page, item.element, item.anchor)
        if functions:
            out += ["## Functions and types", ""]
            self.render_members(out, page, [item.element for item in functions], 3, None)
        return "\n".join(out).rstrip() + "\n"

    def render_class(self, out, page, compound, level, anchor):
        name = short_name(compound)
        out += [heading(level, f"`{name}`", anchor), ""]
        signature = template_header(compound) + f"{compound.get('kind')} {name}"
        bases = [base for base in compound.findall("basecompoundref") if base.get("prot") == "public"]
        if bases:
            signature += " : " + ", ".join(f"public {tidy(base.text)}" for base in bases)
        out += ["```cpp", signature, "```", ""]
        self.render_description(out, page, compound)
        for protection, title in MEMBER_SECTIONS:
            members = [
                member
                for section in compound.findall("sectiondef")
                if section.get("kind").startswith(protection + "-")
                for member in section.findall("memberdef")
            ]
            if protection == "public":
                for member, mapping in self.inherited_members(compound):
                    members.append(member)
                    self.substitutions[member.get("id")] = mapping
            nested = [
                self.compound(inner.get("refid"))
                for inner in compound.findall("innerclass")
                if inner.get("prot") == protection
            ]
            nested = [item for item in nested if item is not None]
            if not members and not nested:
                continue
            if protection != "public":
                out += [f"**{title}**", ""]
            for inner in nested:
                self.render_class(out, page, inner, min(level + 1, 6), f"{anchor}.{short_name(inner)}")
            self.render_members(out, page, members, min(level + 1, 6), anchor)

    def render_concept(self, out, page, concept, anchor):
        out += [heading(2, f"`{short_name(concept)}`", anchor), ""]
        definition = text_of(concept.find("initializer")).strip()
        out += ["```cpp", template_header(concept) + f"concept {short_name(concept)} = {definition};", "```", ""]
        self.render_description(out, page, concept)

    def render_members(self, out, page, members, level, prefix):
        groups = {}
        fields = []
        for member in members:
            if member.get("kind") == "friend" or member.findtext("name").startswith("~") or qualifiers(member.findtext("argsstring") or "").endswith("= delete"):
                continue
            if prefix and is_plain_field(member):
                fields.append(member)
                continue
            groups.setdefault(member.findtext("name"), []).append(member)
        if fields:
            out += ["```cpp", *(self.signature(member) for member in fields), "```", ""]
        for name, overloads in groups.items():
            anchor = anchor_id(f"{prefix}.{name}" if prefix else name)
            out += [heading(level, f"`{name}`", anchor), ""]
            out += ["```cpp", *(self.signature(member) for member in overloads), "```", ""]
            for member in overloads:
                self.render_description(out, page, member)
                if member.get("kind") == "enum":
                    self.render_enum_values(out, page, member)

    def signature(self, member):
        return substitute(member_signature(member), self.substitutions.get(member.get("id"), {}))

    def render_enum_values(self, out, page, member):
        for value in member.findall("enumvalue"):
            text = " ".join(self.blocks(page, value.find("briefdescription")) + self.blocks(page, value.find("detaileddescription")))
            out.append(f"- `{value.findtext('name')}`" + (f": {text}" if text else ""))
        out.append("")

    def render_description(self, out, page, element):
        for block in self.blocks(page, element.find("briefdescription")) + self.blocks(page, element.find("detaileddescription")):
            out += [block, ""]

    def blocks(self, page, element):
        if element is None:
            return []
        result = []
        for para in element.findall("para"):
            result += [block for block in self.para(page, para) if block.strip()]
        return result

    def para(self, page, para):
        blocks = []
        current = [para.text or ""]
        for child in para:
            if child.tag in ("itemizedlist", "orderedlist", "programlisting", "table"):
                blocks.append("".join(current).strip())
                blocks.append(self.block(page, child))
                current = [child.tail or ""]
            else:
                current.append(self.inline(page, child))
                current.append(child.tail or "")
        blocks.append("".join(current).strip())
        return [re.sub(r"[ \t]*\n[ \t]*", " ", block) if not block.startswith(("```", "- ", "1. ", "|")) else block for block in blocks]

    def block(self, page, element):
        if element.tag == "programlisting":
            lines = ["".join(code_text(line)) for line in element.findall("codeline")]
            return "\n".join(["```cpp", *lines, "```"])
        if element.tag == "table":
            rows = [[" ".join(self.blocks(page, entry)) for entry in row.findall("entry")] for row in element.findall("row")]
            if not rows:
                return ""
            lines = ["| " + " | ".join(rows[0]) + " |", "|" + " --- |" * len(rows[0])]
            lines += ["| " + " | ".join(row) + " |" for row in rows[1:]]
            return "\n".join(lines)
        marker = "1." if element.tag == "orderedlist" else "-"
        items = []
        for item in element.findall("listitem"):
            text = " ".join(self.blocks(page, item))
            items.append(f"{marker} {text}")
        return "\n".join(items)

    def inline(self, page, element):
        tag = element.tag
        if tag == "computeroutput":
            refs = element.findall("ref")
            if len(refs) == 1 and not (element.text or "").strip() and not (refs[0].tail or "").strip():
                target = self.link(refs[0].get("refid"), page)
                code = f"`{text_of(refs[0])}`"
                return f"[{code}]({target})" if target else code
            return f"`{text_of(element)}`"
        if tag == "ref":
            target = self.link(element.get("refid"), page)
            return f"[{text_of(element)}]({target})" if target else text_of(element)
        if tag == "ulink":
            return f"[{self.inline_children(page, element)}]({element.get('url')})"
        if tag == "bold":
            return f"**{self.inline_children(page, element)}**"
        if tag == "emphasis":
            return f"*{self.inline_children(page, element)}*"
        if tag == "linebreak":
            return "\n"
        if tag == "sp":
            return " "
        return self.inline_children(page, element)

    def inline_children(self, page, element):
        parts = [element.text or ""]
        for child in element:
            parts += [self.inline(page, child), child.tail or ""]
        return "".join(parts)


def is_plain_field(member):
    """Whether a member is an undocumented data member, which the class lists in one block."""
    documented = text_of(member.find("briefdescription")).strip() or text_of(member.find("detaileddescription")).strip()
    return member.get("kind") == "variable" and not documented


def is_detail(name):
    return "::detail::" in name


def short_name_of(name):
    return name.split("<", 1)[0].strip().rsplit("::", 1)[-1]


def template_arguments(name):
    """The top-level template arguments of a name such as `a< b, c< d, e > >`."""
    if "<" not in name:
        return []
    inside = name[name.index("<") + 1:name.rindex(">")]
    result, depth, current = [], 0, ""
    for character in inside:
        depth += {"<": 1, "(": 1, ">": -1, ")": -1}.get(character, 0)
        if character == "," and depth == 0:
            result.append(tidy(current))
            current = ""
        else:
            current += character
    if current.strip():
        result.append(tidy(current))
    return result


def template_parameters(element):
    parameters = element.find("templateparamlist")
    if parameters is None:
        return []
    result = []
    for parameter in parameters.findall("param"):
        name = parameter.findtext("declname") or parameter.findtext("defname") or text_of(parameter.find("type")).split()[-1]
        result.append(name.removeprefix("..."))
    return result


def substitute(text, names):
    if not names:
        return text
    pattern = r"\b(" + "|".join(re.escape(name) for name in names) + r")\b"
    return re.sub(pattern, lambda match: names[match.group(1)], text)


def short_name(element):
    name = element.findtext("compoundname") or element.findtext("name")
    return name.rsplit("::", 1)[-1]


def text_of(element):
    if element is None:
        return ""
    return "".join(element.itertext())


def code_text(element):
    parts = [element.text or ""]
    for child in element:
        parts.append(" " if child.tag == "sp" else "".join(code_text(child)))
        parts.append(child.tail or "")
    return parts


def anchor_id(name):
    return re.sub(r"[^\w.-]", lambda match: f"-{ord(match.group()):x}", name)


def heading(level, text, anchor):
    return f'{"#" * level} {text} {{ #{anchor} }}'


def template_header(element):
    parameters = element.find("templateparamlist")
    if parameters is None:
        return ""
    result = []
    for parameter in parameters.findall("param"):
        text = tidy(text_of(parameter.find("type")))
        name = parameter.findtext("declname") or parameter.findtext("defname")
        if name:
            text += f" {name}"
        default = parameter.find("defval")
        if default is not None:
            text += f" = {tidy(text_of(default))}"
        result.append(text)
    header = f"template <{', '.join(result)}>\n"
    requires = element.find("requiresclause")
    if requires is not None:
        header += f"    requires {text_of(requires).strip()}\n"
    return header


def tidy(text):
    text = " ".join(text.split())
    text = re.sub(r"<\s+", "<", text)
    text = re.sub(r"\s+>", ">", text)
    text = re.sub(r"\s+([&*]+)(?=[\s,)>]|$)", r"\1", text)
    text = re.sub(r"\s*,\s*", ", ", text)
    text = re.sub(r"\(\s+", "(", text)
    text = re.sub(r"=(default|delete|0)\b", r"= \1", text)
    return text


def parameters(member):
    result = []
    for parameter in member.findall("param"):
        text = tidy(text_of(parameter.find("type")))
        name = parameter.findtext("declname")
        if name:
            text += f" {name}"
        array = parameter.findtext("array")
        if array:
            text += array
        default = parameter.find("defval")
        if default is not None:
            text += f" = {tidy(text_of(default))}"
        result.append(text)
    return ", ".join(result)


def qualifiers(argsstring):
    depth = 0
    for index, character in enumerate(argsstring):
        depth += {"(": 1, ")": -1}.get(character, 0)
        if character == ")" and depth == 0:
            return tidy(argsstring[index + 1:])
    return ""


def member_signature(member):
    kind = member.get("kind")
    name = member.findtext("name")
    type_text = tidy(text_of(member.find("type")))
    if kind == "enum":
        strong = "enum class" if member.get("strong") == "yes" else "enum"
        values = ", ".join(value.findtext("name") for value in member.findall("enumvalue"))
        return f"{strong} {name} {{ {values} }};"
    if kind == "typedef":
        return f"using {name} = {type_text.removeprefix('using ').strip()};" if not type_text.startswith("typedef") else f"{type_text} {name};"
    prefix = ""
    if member.get("static") == "yes":
        prefix += "static "
    if member.get("virt") in ("virtual", "pure-virtual") and "override" not in (member.findtext("argsstring") or ""):
        prefix += "virtual "
    if member.get("explicit") == "yes":
        prefix += "explicit "
    if member.get("constexpr") == "yes" and "constexpr" not in type_text:
        prefix += "constexpr "
    if kind == "variable":
        initializer = tidy(text_of(member.find("initializer")))
        return template_header(member) + f"{prefix}{type_text} {name}{member.findtext('argsstring') or ''}{(' ' + initializer) if initializer else ''};"
    signature = f"{prefix}{type_text} {name}".strip() if type_text else f"{prefix}{name}"
    suffix = qualifiers(member.findtext("argsstring") or "")
    return template_header(member) + f"{signature}({parameters(member)}){(' ' + suffix) if suffix else ''};"


def main():
    source, output = Path(sys.argv[1]), Path(sys.argv[2])
    converter = Converter(source)
    converter.collect()
    converter.write(output)
    if len(sys.argv) > 3:
        converter.write_navigation(Path(sys.argv[3]), output.name)


if __name__ == "__main__":
    main()
