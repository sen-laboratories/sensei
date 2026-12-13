# SEN Notes

A journal in plain Markdown files. **Add Journal Entry…** in the SEN menu of the Deskbar opens the note of today in the Library of the current context (`Library/<Context>/Journal`), and makes it from a template if there is none yet.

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

The journal ontology brings the templates (in `data/sen/ontologies/journal/templates`): `log-productivity.md` for logs, `plan-day.md` for plans, `reflection-evening.md` for reflections, and `creative-thought.md` to choose. The settings list them with a check box each: a new entry of a kind takes the first checked template of that kind (`kind` in its front matter; `log` without one), so drag a row to prefer one. The description of the selected one is below the list, and **Edit** (or a double click) makes a copy in `~/config/settings/sen/notes/templates`, which then counts instead of the one of the same name; other `.md` files put there are listed too.

A template is front matter and text. In its front matter `title` is the title of a new entry, `tags` are its tags; `description` and `prov:used` (where the template comes from) are about the template and are not written into entries. Placeholders (as in Obsidian):

`{{longdate}}` (the date in full, as your locale writes it), `{{date}}`, `{{date:D MMMM YYYY}}`, `{{time}}`, `{{title}}`, `{{kind}}`, `{{weekday}}`, `{{context}}`, `{{template}}`

## Command line

    SenNotes --today [--kind plan] [--no-open]
    SenNotes --date 2026-12-24 --kind plan
    SenNotes --sync note.md
