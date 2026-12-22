# SEN Notes

A journal in plain Markdown files. **Journal** in the SEN menu of the Deskbar opens today's entry of the default template in the Library of the current context (`Library/<Context>/Journal`), and makes it from that template if there is none yet. Its submenu has the other templates in use, the default one in bold: each template has its own entry of a day.

A journal entry is a `text/markdown` file with the semantic type **Journal Entry**, so every editor works with it. Shoji shows it with its attributes and its text, and a double click on the note opens it there (**Open With** still offers your text editors):

| Attribute | |
| --- | --- |
| `dc:title` | the title |
| `dc:date` | the day that the entry is about, which may be in the past or the future |
| `SEN:entryKind` | `log`, `reflection`, `plan` or `spark` |
| `dc:subject` | tags, separated by commas; each becomes a **label** of the entry |
| `prov:used` | the template that the entry was made from |

## Tags

When an entry is enriched (Shoji does it when the tags change; **Enrich** in the menu of the file does it too), its tags become labels of the current context. Labels that are no longer in the list are unlinked; labels that you added yourself, and the context of the note, stay.

A note may carry YAML front matter. What it says (`date`, `kind`, `title`, `tags` or `keywords`) is taken **where the file has no attribute yet**: once an attribute is there, it counts, and the text of the file is never changed. **Show front matter?** in the settings says whether the journal window shows it: **Hide** (the default), or a block labelled *Meta* that starts **Folded** or **Open**. The preview never shows it.

**Apply to all** (beside *Preview*) gives every template the font, size and background of the selected one; it asks first when that would replace a look that you chose yourself. The rules that choose a template start as: *Plan day* in the morning, *Log productivity* by day, *Reflection evening* in the evening, else *Creative thought*.

## Templates

The journal ontology brings the templates (in `data/sen/ontologies/journal/templates`): `log-productivity.md` for logs, `plan-day.md` for plans, `reflection-evening.md` for reflections, and `creative-thought.md` for sparks (a creative thought, hypothesis, or emerging connection). The settings list them with a check box each. The checked ones are in the Journal menu; a kind (`kind` in the front matter; `log` without one) takes the first checked template of it, so drag a row to prefer one. When the kind of an entry changes and several templates have the new kind, you choose which to apply. **Default template** says which one the Journal menu itself opens.

The description of the selected template is below the list. A click on a name makes a copy in `~/config/settings/sen/notes/templates` and opens it; the copy counts instead of the one of the same name. **Browse…** opens that folder; other `.md` files put there are listed too.

A template is front matter and text. In its front matter `title` is the title of a new entry, `tags` are its tags; `description`, `prov:used` (where the template comes from) and `file_name` are about the template and are not written into entries. Placeholders (as in Obsidian):

`{{longdate}}` (the date in full, as your locale writes it), `{{date}}`, `{{date:D MMMM YYYY}}`, `{{time}}`, `{{title}}`, `{{kind}}`, `{{weekday}}`, `{{context}}`, `{{template}}`

## Which template an entry gets

Choosing **Journal** itself takes the **default template**, unless a rule fits. The settings have a short table of rules (**+** and **−** add and remove one): a template, a time of day (morning 5–11, daytime 11–17, evening 17–23, night 23–5), a context and a place (the city or country where you are, as the location server Basho tells it; offered only where Basho is installed). Each condition may be "any". The first rule from the top that fits wins, so drag a row to give it precedence. For a plan in the morning and a reflection in the evening, two rules are enough; the rest of the day gets the default. The conditions only choose the template: the entry is saved in the journal of the current context either way, it is not linked to the place, and nothing happens by itself when the context or the place changes.

## Titles and file names

A template says how its entries are titled (`title` in its front matter) and how their files are named (`file_name`); the settings have a field for each (**Title pattern** and **File name pattern**, for the selected template), so the file of an entry need not carry its title. Both start as the word of the kind and the date: `Log {{date}}`, `Plan {{date}}`, `Reflection {{date}}`, `Thought {{date}}`, without dashes or parentheses, so the file `Reflection 2026-12-18.md` has the title *Reflection 2026-12-18*. The pattern of the file name needs `{{date}}`. An empty field brings the usual pattern back.

## Style

A template says how the text of its entries looks, in its front matter:

    style: { font: "Courier Prime", size: 13, background: "#fbf7ee" }

Under **Template style**, choose font and background for the template that is selected in the list; **Preview** opens a read-only sample that follows the selection and your changes. Only the text is styled, never the front matter. A font that is not installed is left out. The package `journal_fonts` brings free fonts that are offered first.

## Command line

    SenNotes --today [--kind plan | --template plan-day.md] [--no-open]
    SenNotes --date 2026-12-24 --kind plan
    SenNotes --sync note.md
