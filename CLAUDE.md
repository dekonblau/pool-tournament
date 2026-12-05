# pool_tournament — Backdrop CMS Module

## What this project is
Backdrop CMS 1.x module that manages pool tournaments. It connects to a separate
bracket manager app (React/Node.js) running on saturn (192.168.0.173) via REST API.

## Servers
- **uranus** (192.168.0.174) — this machine; Apache2, Backdrop CMS, webroot `/var/www/backdrop`, URL `kipspool.itadria.net`
- **saturn** (192.168.0.173) — bracket manager app; Node.js/Express on port 3001 (API), Vite on port 5173 (React frontend)
- SSH from uranus to saturn: `ssh dekonblau@192.168.0.173`
- SSH from saturn to uranus: `ssh dekonblau@192.168.0.174`

## Module location
`/var/www/backdrop/modules/custom/pool_tournament/`
Git repo initialized here (first commit ec318d8). Backdrop 1.x, no drush — use `bee` CLI instead.

## Bracket Manager API (saturn)
- Base URL (from uranus): `http://192.168.0.173:3001/api`
- Auth: `X-Api-Key` header on all POST/PATCH/DELETE; GETs are public
- API key stored in Backdrop config: `pool_tournament.settings:bracket_api_key`
- Configured at: `kipspool.itadria.net/admin/config/pool-tournament/settings`
- PHP wrapper: `includes/pool_tournament.bracket.inc` — covers all endpoints
- To inspect saturn's API source: `ssh dekonblau@192.168.0.173 "cat /var/www/bracket-manager/server/index.ts"`

## Bracket Manager API endpoints (all prefixed /api)
- GET    /tournaments
- POST   /tournament               { name }
- PATCH  /tournament/:id           { name }
- POST   /tournament/:id/start
- DELETE /tournament/:id
- GET    /tournament/:id/stages
- POST   /stage                    { tournamentId, name, type, settings, seeding? }
- DELETE /stage/:id
- GET    /stage/:id/participants
- GET    /stage/:id/standings
- GET    /stage/:id/current-matches
- PATCH  /seeding/:stageId         { seeding: string[] }
- POST   /stage/:id/reset-seeding
- POST   /participant              { tournamentId, names: string[] }
- PATCH  /participant/:id          { name }
- DELETE /participant/:id
- PATCH  /match                    { id, status, opponent1, opponent2 }
- POST   /match/:id/reset
- GET    /export

## Architecture

### Tournament = node content type (not custom entity)
Gets Views, layouts, path aliases for free. Fields on tournament node:
- `body` — description
- `field_bracket_manager_id` — int, links to bracket manager tournament ID
- `field_game_type_id` — **taxonomy_term_reference** (vocabulary `game_type`), stores
  the most specific term picked (a variant's tid if one applies, else the base game's)
- `field_player_type_id` — int, references player_type entity (still a custom entity)
- `field_venue_id` — **entityreference** (target type `node`, bundle `venue`) — converted
  from plain `number_integer` 2026-12-04
- `field_sanctioning_body_id` — **taxonomy_term_reference** (vocabulary `sanctioning_body`)
  — converted from plain `number_integer` 2026-12-04
- `field_max_players` — int
- `field_registration_open` — boolean
- `field_tournament_date` — datetime
- `field_tournament_type_id` — **removed 2026-12-04**, see below.

**Rating cap / Handicapped (2026-12-04):** two orthogonal checkboxes directly on the
tournament form (`pool_tournament_tournament_node_form_alter()`), not backed by any
field or stored boolean of their own -- fully recoverable from whether
`pool_tournament_tournament_extra.rating_threshold` / `.handicap_points_per_game` are
non-NULL. These replaced the `tournament_type` custom entity, whose 4 bundles (open/
handicapped/fargo_limit/fargo_limit_handicapped) were exactly these two booleans
flattened into enumerated combinations.

### Custom entities (2 total, both fieldable via entity_plus)
Follow the ed4 pattern: EntityPlusController, bundles stored as config files, loaded
dynamically in `hook_entity_info_alter()` via `config_get_names_with_prefix()`. venue,
sanctioning_body, and rating_authority were also custom entities until 2026-12-04 --
see the taxonomy/node sections below for where they went and why.

1. **player** — pool player
   - Base table: `pool_tournament_player`
   - Base columns: player_id, bundle, label, uid, member_id, membership_id, fargo_rating,
     robustness, location, gender, status, created
   - Bundles: `player.bundle.player` (one default bundle)
   - Fargo Rate API integration for lookup by name or member ID
   - `gender` (male/female/unspecified, added 2026-12-04) -- used by the Mixed-pairing
     composition check in `pool_tournament_roster_add_form_validate()` (see Groups
     below). NULL and 'unspecified' both mean "not eligible for Mixed."
   - Player form (`pool_tournament_player_form()`): **Full Name** (the Fargo-matched
     name, `label`) and **Backdrop User Account** (the linked user's own username --
     their own choice of name/nickname, intentionally independent of Full Name) are
     deliberately separate, unrelated fields -- no new fields on the Backdrop `user`
     entity. The "Clear / new search" Fargo button resets both of these plus all 5
     Fargo data fields (form-state only, nothing written to the DB unless "Save
     player" is clicked after). When a player has no linked account yet
     (`empty($player->uid)`), a **Create a Backdrop user account for this player**
     checkbox appears -- the reverse of `admin/people/create`'s "check Pool Player
     role" → auto-route to `player/add` flow
     (`pool_tournament_user_register_pool_player_submit()`). When checked, the
     Backdrop User Account field is reinterpreted as the desired *new* username
     (validated via `user_validate_name()`/uniqueness instead of being looked up),
     and the new account is created with the `pool_player` role plus the standard
     core "account created by admin" welcome email.

2. **player_type** — type/format of play
   - Base table: `pool_tournament_player_type`
   - Bundles: singles, partners, team -- **collapsed from 7 to 3 on 2026-12-04**.
     partners_general/partners_mixed/partners_scotch/partners_mixed_scotch were one
     category (a 2-player side) crossed with two independent booleans (Mixed, Scotch),
     not distinct categories; those two now live per-tournament on
     `pool_tournament_tournament_extra` (`mixed`/`scotch` columns) instead, gated by the
     selected player_type bundle (Mixed only for `partners`; Scotch for `partners` or
     `team`).
   - `min_players`/`max_players` (replaced the old `players_per_side` column, which was
     dead outside this entity's own CRUD form): singles 1/1, partners 2/2 (fixed), team
     3/5 (a range -- the specific size for a given tournament is entered per-tournament
     in `pool_tournament_tournament_extra.team_size`, and is also the group size
     `_pool_tournament_group_target_size()` enforces -- see Groups below).

### venue — node content type, not a custom entity (converted 2026-12-04)
Real per-instance data (address/city/state/zip/phone/num_tables) and a single, never-
varied bundle -- the same "should be a node" shape `tournament` itself already is. See
`_pool_tournament_create_venue_content_type()`/`_create_venue_fields()` in
`pool_tournament.install`.
- Content type `venue`: `field_address`, `field_city`, `field_state`, `field_zip`,
  `field_phone` (plain textfields), `field_num_tables` (`number_integer`).
- Phone gets normalized to `(xxx) xxx-xxxx` on save -- `hook_node_presave()` in
  `pool_tournament.module`, reusing `_pool_tournament_normalize_phone()`.
- Anti-autofill `autocomplete=off` on address/city/state/zip/phone is set in
  `hook_form_alter()`'s `venue_node_form` branch, not a per-field setting.
- Managed via core's own node admin (`node/add/venue`, `admin/content`), not a custom
  page.

### sanctioning_body, rating_authority — taxonomy vocabularies, not custom entities
(converted 2026-12-04)
Both had a single real data point beyond label (`rulebook_url` for sanctioning_body,
"has a live API lookup" for rating_authority -- previously a bundle-name string check,
`== 'fargo'`), which becomes one attached Field API field on the vocabulary's own terms
instead of a base-table column. See `_pool_tournament_create_sanctioning_body_
vocabulary()`/`_create_rating_authority_vocabulary()` in `pool_tournament.install`.
- `sanctioning_body` (flat, no hierarchy): terms BCA, APA. `field_rulebook_url` (plain
  text field) on each term.
- `rating_authority` (flat): terms Fargo Rate, APA Equalizer. `field_has_live_lookup`
  (`list_boolean`) on each term -- TRUE only for Fargo Rate; checked in
  `pool_tournament_rating_eligibility()` (`pool_tournament.matching.inc`) instead of the
  old bundle-name check.
- Both managed via core's own taxonomy UI (`admin/structure/taxonomy/<name>`), not a
  custom admin page.

### game_type — taxonomy vocabulary, not a custom entity (converted 2026-12-04)
Its bundles never carried data beyond a label, and the base-game/variant relationship
(e.g. 8-Ball -> Bank, Last Pocket) is exactly what taxonomy hierarchy gives natively --
see `_pool_tournament_create_game_type_vocabulary()` in `pool_tournament.install`.
- Vocabulary machine name: `game_type`, single-parent hierarchy.
- Top-level terms (base games): 8-Ball, 9-Ball, 10-Ball, One Pocket, Straight, Cribbage.
- Child terms (exclusive rule variants, only 8-Ball has any): Bank, Last Pocket. 9-Ball/
  10-Ball have no variants -- "rotation" (always hit the lowest-numbered ball) is just
  what those games fundamentally are, not a toggle; this is why an earlier
  `9ball_rotating` bundle was dropped rather than kept.
- Managed via core's own taxonomy UI (`admin/structure/taxonomy/game_type`), not a
  custom admin page.
- Tournament form: two cascading `radios` elements (base game, then variant filtered to
  the selected base's children via AJAX) -- see
  `pool_tournament_tournament_node_form_alter()`. The real `field_game_type_id` widget is
  hidden (`#access => FALSE`); `pool_tournament_tournament_game_type_validate()` writes
  the resolved tid into `$form_state['values']` directly.

### Groups — minimal TD-assigned partners/team pairing (added 2026-12-04)
Table `pool_tournament_group` (group_id, nid, responsible_player_id, created) plus a
nullable `group_id` FK column on `pool_tournament_registration`. Deliberately minimal
-- built only to make Mixed-pairing gender validation possible, not the fuller
self-service/RP/Fargo-budget-search design in memory (site owner's explicit choice;
that fuller design stays parked). All logic lives in
`includes/pool_tournament.registration.inc`:
- TD/admin-only, via the roster page (`pool_tournament_roster_add_form()`) -- no
  self-service pairing. Singles tournaments have no grouping concept at all (the
  group_id select is absent from the form).
- `_pool_tournament_group_target_size($node)`: 2 for partners (fixed), the per-
  tournament `team_size` for team, NULL (no limit enforced) for singles or if team_size
  isn't set yet.
- Size and Mixed-composition (one male + one female, NULL/unspecified never eligible)
  are validated in `pool_tournament_roster_add_form_validate()` at assignment time only
  -- not re-checked continuously (e.g. if a gender is edited after pairing).
- Removing a player (`pool_tournament_unregister_player()`, shared by both self-service
  withdrawal and TD roster removal) keeps a group's RP valid automatically: promotes the
  earliest-remaining member if the RP left, deletes the group if it's now empty.

### Player preferences (M2M)
Table: `pool_tournament_player_preference` (player_id, preference_type, entity_id)
preference_type is one of: game_type, player_type, venue, sanctioning_body
(`tournament_type` preferences were deleted when that entity was removed.)
`entity_id` holds a taxonomy tid for `game_type`/`sanctioning_body`, a node id for
`venue`, a custom-entity id for `player_type`. Used by `hook_views_query_alter` to
filter `/tournaments` listing for logged-in player --
`_pool_tournament_preference_field_column()` maps each field to its real storage column
(`tid`, `target_id`, or `value`).

**Edited on the player edit form, not a separate tab (changed 2026-12-04).** The 4
preference checkbox fieldsets live directly in `pool_tournament_player_form()`
(only shown once the player exists -- `$player->id()`), saved by
`_pool_tournament_save_player_preferences($player_id, $values)` after
`$player->save()`. There used to be a dedicated `player/%player/preferences` tab with
its own save form (`pool_tournament_player_preferences_form()`) -- removed; saved
preferences and the ephemeral ad-hoc search (below) are deliberately two different
things (persistent + DB-backed vs. never-saved), so having two tabs that both ended up
being "a preferences UI" was redundant once the ad-hoc search existed on its own tab.

### Ad-hoc preference search, both directions (added 2026-12-04)
`pool_tournament_preferences_match()` (`pool_tournament.matching.inc`) is the one
comparison both directions reuse unchanged -- preference_type => [preferred ids] vs.
preference_type => single id, "no preference on a dimension = no restriction." Neither
screen below writes to `pool_tournament_player_preference`; both are pure search tools.
Both forms use the same pattern: submit stores the submitted criteria in
`$form_state['storage']`, sets `$form_state['rebuild'] = TRUE`, and the form builder
itself appends a `$form['results']` fieldset when that storage key is set -- no separate
results page.
- **"Find tournaments"** (`player/%player/find-tournaments`, `pool_tournament_player_
  preferences_access()` gating -- own linked player, or an admin/player-manager):
  a player's ad-hoc tournament search, pre-filled from their *saved* preferences (now
  edited on the player edit form, see above) but never saving over them. Checkboxes
  (multi-select), same 4 dimensions and `#options` helpers the old preferences form
  used. Query: `_pool_tournament_find_matching_tournaments()` -- scoped to upcoming/open
  tournaments only (`field_registration_open` = Open AND `field_tournament_date` >= now),
  via `_pool_tournament_apply_preference_filter()` (extracted from, and now also used
  by, `pool_tournament_tournaments_page()`'s own saved-preference filter). Reachable
  without knowing your own player id via `my-player/find-tournaments` (see Navigation
  below).
- **"Find players"** (`find-players`, top-level path, `pool_tournament_td_or_admin_
  access()` gating -- admin, or TD of at least one tournament): a TD/TA's hypothetical-
  parameters search -- "if I set up a tournament with these parameters, who would it
  draw?" (the previously-parked "step 6b" idea). Single-value `select` dropdowns
  ("- Any -" default), not checkboxes -- a real tournament has exactly one value per
  dimension, matching `pool_tournament_tournament_node_params()`'s shape. Leaving a
  dimension "- Any -" means a player with a *specific* preference there won't match --
  same unset-field semantics a real tournament already has, just now visible to the
  TD/TA (documented in the form's own field descriptions). Query:
  `_pool_tournament_find_matching_players()`, a plain per-player loop (small player
  count at this site's scale, no new SQL join needed).
- **Explicitly NOT built here** (separate future work, flagged in the same planning
  discussion): the fuller TD/Tournament-Admin role model -- multi-TD-per-venue, one-TD-
  per-stage, a new Tournament Admin (TA) role with elevated bracket-manager permissions
  beyond what a plain TD can do (e.g. deleting a started tournament, editing/deleting a
  player). `pool_tournament_td_or_admin_access()` is only today's existing TD/admin
  notion made usable without a node -- it does not implement that role split.

## Key files
- `pool_tournament.module` — all hooks, menu, entity info, page callbacks
- `pool_tournament.install` — schema + hook_install/uninstall + all update hooks,
  including the game_type/sanctioning_body/rating_authority taxonomy vocabulary setup
  and the venue content type setup
- `pool_tournament.info` — module metadata
- `entities/Player.php`, `entities/PlayerType.php` — the only 2 remaining entity
  classes (GameType.php/TournamentType.php removed 2026-12-04 with the first rework
  pass; Venue.php/SanctioningBody.php/RatingAuthority.php removed the same day with
  this second pass)
- `includes/pool_tournament.admin.inc` — settings form, bundle CRUD (player_type only
  now -- fully generic, no per-type code)
- `includes/pool_tournament.bracket.inc` — bracket manager API wrapper
- `includes/pool_tournament.fargo.inc` — Fargo Rate API (fargorate.com)
- `includes/pool_tournament.forms.inc` — player form (incl. saved preferences and the
  create-account checkbox), ad-hoc search forms, generic entity form (player_type
  only), tournament node form cascade (game type, player type, format/eligibility
  modifiers)
- `includes/pool_tournament.registration.inc` — roster, self-service register/
  withdraw, and groups (minimal TD-assigned partners/team pairing, see above)
- `config/` — bundle JSON files (player.bundle.player, player_type: 3) +
  pool_tournament.settings.json. game_type/tournament_type/venue/sanctioning_body/
  rating_authority bundle JSON files were all removed 2026-12-04.

## Fargo Rate API
URL: `https://dashboard.fargorate.com/api/indexsearch?q=<name_or_memberid>`
Returns JSON; `value[0]` has: readableId, rating, robustness, location, firstName, lastName.
PHP wrapper: `includes/pool_tournament.fargo.inc`

## Admin routes
- `admin/config/pool-tournament/settings` — API key + base URL + ping
- `admin/structure/player-bundle` — player entity bundle management
- `admin/structure/player-type-bundle` — player_type bundle management
- `admin/structure/taxonomy/game_type`, `.../sanctioning_body`, `.../rating_authority` —
  vocabulary/terms (core taxonomy UI, not a custom page)
- `node/add/venue`, `admin/content` — venue nodes (core node UI, not a custom page)
- `find-players` — TD/TA hypothetical-parameters player search (see "Ad-hoc preference
  search" above)

## Entity instance routes
- `player` / `player/add` / `player/%id` / `player/%id/edit`
- `player/%id/find-tournaments` — ad-hoc tournament search tab (saved preferences are
  edited on `player/%id/edit` itself now, see "Player preferences" above)
- `player-type` / `player-type/add` / `player-type/%id` / `player-type/%id/edit`
- `tournaments` — upcoming tournaments (filtered by player preferences if logged in)
- `my-player`, `my-player/edit`, `my-player/find-tournaments` — redirect to the
  equivalent `player/<id>[/suffix]` for the current user's own linked player
  (`pool_tournament_my_player_redirect()`), so a `pool_player`-role user never needs to
  know their own player id.

## Navigation (rebuilt 2026-12-04, code-owned)
Everything lives in Backdrop's own **Main menu** (`main-menu`) now --
`_pool_tournament_create_navigation_menu()`/`_pool_tournament_ensure_menu_link()` in
`pool_tournament.install`, called from both `hook_install()` (fresh installs) and
update hook 1027 (this site). Idempotent and self-healing: re-running it updates an
existing link's title/weight to match rather than skipping or duplicating, which is
also how `tournaments`' pre-existing link (from this module's own older inline
`hook_menu()` `'menu_name' => 'main-menu'` shortcut, since removed in favor of this one
function owning the whole structure) got absorbed cleanly. Structure (weight order):
Tournaments (+Add Tournament) → Venues (+Add Venue, `admin/content?type=venue` --
no dedicated listing page) → Players (+Add Pool Player) → Player Types (+Add Player
Type) → Game Setup (+ the 3 taxonomy vocabularies) → Find Players → My Tournament
Tools (+ the 3 `my-player` shortcuts) → Settings. No separate role-visibility system
needed -- Backdrop's menu renderer already re-checks each link's target route's own
`access_callback`/`access_arguments`, so e.g. Venues/Game Setup/Settings simply don't
render for a `pool_player`-role user, and My Tournament Tools doesn't render for
anyone without a linked player (including the site's own `uid 1` admin account,
confirmed live -- it has no player record).

**Replaced a by-hand, sidebar-only menu.** A custom menu (`menu.menu.pool-tournament`,
block placed in the `default` layout's `sidebar` region) existed before this, built
through the UI with no code anywhere creating it -- confirmed it never rendered on the
`home` layout at all (no sidebar block there), which is why a working `/venue/add` URL
still felt "gone" once that page's own route disappeared with the venue→node
conversion. Update hook 1027 deletes that menu and removes its block placement
(`_pool_tournament_remove_old_navigation_menu()`); `hook_uninstall()` tears down both
the roles/permissions and every Main menu link this module created.

## Roles and permissions (code-owned, added 2026-12-04)
`_pool_tournament_create_roles_and_permissions()` (`pool_tournament.install`), called
from both `hook_install()` and update hook 1027 -- needed since this module will be
dropped onto a fresh Backdrop install once the player/tournament query work is done,
and anything only configured by hand on uranus today wouldn't exist there:
- **`pool_player`** -- created if missing (it's referenced by machine name in code
  already, `pool_tournament_user_register_pool_player_submit()` and the player form's
  new-account path, but was never actually created by any code before this -- a real
  latent bug on a fresh install, not just a nav gap). Grants: `view players`, `edit own
  player`, `access user contact forms`.
- **`tournament_director`** -- created if missing, mirroring this site's current live
  permission set (which predates any code managing it) plus `access content overview`/
  `create venue content`/`edit any venue content`/`delete any venue content` (real
  gaps in the live set -- without them this role couldn't see `admin/content` or touch
  venues at all, defeating the point of its new Venues nav entry). **This is today's ad
  hoc shape, not a finished design** -- revisit when the fuller TD/Tournament-Admin
  role split (multi-TD-per-venue, one-TD-per-stage, a TA role with elevated bracket-
  manager permissions -- see the pool-tournament-td-and-sync-design project memory) gets
  designed for real.
- **`editor`** (Backdrop's own default role, not created by this module) -- granted the
  correct `create venue content`/`edit any venue content`/`delete any venue content`.
  Its live permission list had the stale plural `create venues content` etc., which
  matches no permission `node.module` actually defines (confirmed via
  `node_type_get_types()` -- the content type's machine name is singular) and so
  silently granted nothing; left in place as harmless dead weight rather than stripped.
- **`administrator`** -- untouched; it's already Backdrop's designated bypass role
  (`system.core:user_admin_role`) on every install, standard and not this module's
  concern.

## Cache clearing
```bash
cd /var/www/backdrop && bee cache-clear
# Select 0 for All
```

## Open items
1. The fuller partner/team workflow (self-service "interested player" pool, RP search/
   invite via the Contact module, Fargo-budget search, team-sum rating cap) stays parked
   exactly as described in memory -- only the minimal TD-assigned grouping needed for
   Mixed-pairing validation was built 2026-12-04 (see Groups above).
2. TD/Tournament-Admin role model (multi-TD-per-venue, one-TD-per-stage, a new TA role
   with elevated bracket-manager permissions beyond plain TD) -- raised 2026-12-04 while
   scoping the "Find Players" search, explicitly deferred as separate future work until
   stage-level BM sync is designed (today's model is still one TD per tournament, no
   stages at all on the Backdrop side). `pool_tournament_td_or_admin_access()` only
   reuses today's existing TD/admin notion, not this role split.
3. Views config JSON (`pool_tournament_upcoming`) for `/tournaments` — currently falls back
   to a bare SQL query, though field_game_type_id/field_sanctioning_body_id (taxonomy_term_
   reference) and field_venue_id (entityreference) all being real reference fields now
   means a real View could use native relationships/filters for every dimension except
   player_type (still a plain number_integer field, since player_type stays a custom
   entity).
4. ~~`venue` node permissions not granted to any role~~ — fixed 2026-12-04, see "Roles
   and permissions" above (`tournament_director`/`editor` both granted the real venue
   content permissions).
5. ~~Ref entity add routes may have same shim bug as `player/add/%bundle`~~ — checked
   2026-09-28: already fixed generically. All ref entity types share `pool_tournament_ref_
   entity_add_form_page()`, which always wraps the raw bundle string via `entity_create()`
   before handing off to the form. Verified live, no bug found.
