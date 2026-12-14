# SEN Notes

A journal in plain Markdown files. **Journal** in the SEN menu of the Deskbar opens today's entry of the default template in the Library of the current context (`Library/<Context>/Journal`), and makes it from that template if there is none yet. Its submenu has the other templates in use, the default one in bold: each template has its own entry of a day.

A journal entry is a `text/markdown` file with the semantic type **Journal Entry**, so every editor works with it. Shoji shows it with its attributes and its text, and a double click on the note opens it there (**Open With** still offers your text editors):

| Attribute | |
| --- | --- |
| `dc:title` | the title |
| `dc:date` | the day that the entry is about, which may be in the past or the future |
| `SEN:entryKind` | `log`, `reflection` or `plan` |
| `dc:subject` | tags, separated by commas; each becomes a **label** of the entry |
| `prov:used` | the template that the entry was made from |

## Tags

When an entry is enriched (Shoji does it when the tags change; **Enrich** in the menu of the file does it too), its tags become labels of the current context. Labels that are no longer in the list are unlinked; labels that you added yourself, and the context of the note, stay.

A note may carry YAML front matter. What it says (`date`, `kind`, `title`, `tags` or `keywords`) is taken **where the file has no attribute yet**: once an attribute is there, it counts, and the text of the file is never changed.

## Templates

The journal ontology brings the templates (in `data/sen/ontologies/journal/templates`): `log-productivity.md` for logs, `plan-day.md` for plans, `reflection-evening.md` for reflections, and `creative-thought.md` to choose. The settings list them with a check box each. The checked ones are in the Journal menu; a kind (`kind` in the front matter; `log` without one) takes the first checked template of it, so drag a row to prefer one. When the kind of an entry changes and several templates have the new kind, you choose which to apply. **Default template** says which one the Journal menu itself opens.

The description of the selected template is below the list. A click on a name makes a copy in `~/config/settings/sen/notes/templates` and opens it; the copy counts instead of the one of the same name. **Browse…** opens that folder; other `.md` files put there are listed too.

A template is front matter and text. In its front matter `title` is the title of a new entry, `tags` are its tags; `description` and `prov:used` (where the template comes from) are about the template and are not written into entries. Placeholders (as in Obsidian):

`{{longdate}}` (the date in full, as your locale writes it), `{{date}}`, `{{date:D MMMM YYYY}}`, `{{time}}`, `{{title}}`, `{{kind}}`, `{{weekday}}`, `{{context}}`, `{{template}}`

## Command line

    SenNotes --today [--kind plan | --template plan-day.md] [--no-open]
    SenNotes --date 2026-12-24 --kind plan
    SenNotes --sync note.md
