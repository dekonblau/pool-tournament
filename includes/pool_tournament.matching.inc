<?php
/**
 * @file
 * Player/tournament-parameter matching and Fargo eligibility.
 *
 * Backs two things: notifying players when a new tournament matches their
 * preferences, and (later) letting a TD check how many players match a
 * hypothetical set of parameters before actually creating a tournament.
 * Both need the same core comparison, so it's factored out here rather
 * than tied to a specific node or form.
 */

/**
 * Checks whether a player's preferences match a set of tournament
 * parameters.
 *
 * Same "unset = no restriction" semantics as the /tournaments listing
 * filter (pool_tournament_tournaments_page()): a dimension the player has
 * no preference for imposes no restriction and always matches. A
 * dimension with a preference set only matches if $params has a value for
 * that dimension AND it's one of the preferred IDs.
 *
 * @param array $prefs
 *   Player preferences as returned by
 *   _pool_tournament_player_preferences_load() -- keyed by preference_type
 *   (see _pool_tournament_preference_field_map()), each value an array of
 *   preferred entity IDs.
 * @param array $params
 *   Candidate tournament parameters, keyed the same way as $prefs, each
 *   value a single entity ID (or NULL/absent if that dimension isn't set
 *   for this candidate -- e.g. a hypothetical set of parameters that
 *   hasn't picked a venue yet).
 *
 * @return bool
 *   TRUE if every dimension the player has a preference for is satisfied.
 */
function pool_tournament_preferences_match(array $prefs, array $params) {
  foreach ($prefs as $ptype => $preferred_ids) {
    if (empty($preferred_ids)) {
      // No preference on this dimension -- doesn't restrict the match.
      continue;
    }
    if (empty($params[$ptype]) || !in_array($params[$ptype], $preferred_ids)) {
      return FALSE;
    }
  }
  return TRUE;
}

/**
 * Extracts a tournament node's parameters into the same shape
 * pool_tournament_preferences_match() expects for $params.
 *
 * @param object $node
 *   A tournament node, with Field API values attached (as they are on any
 *   normally-loaded node).
 *
 * @return array
 *   Keyed by preference_type, each value the node's field value as an int,
 *   or NULL if that field isn't set on this node.
 */
function pool_tournament_tournament_node_params($node) {
  $params = array();
  foreach (_pool_tournament_preference_field_map() as $ptype => $field_name) {
    $column = _pool_tournament_preference_field_column($field_name);
    $value = isset($node->{$field_name}[LANGUAGE_NONE][0][$column])
      ? $node->{$field_name}[LANGUAGE_NONE][0][$column]
      : NULL;
    $params[$ptype] = ($value !== NULL && $value !== '') ? (int) $value : NULL;
  }
  return $params;
}

/**
 * Checks a player's eligibility against a rating authority + threshold,
 * via a fresh live lookup (never the player's stored rating -- it could
 * be stale).
 *
 * Only a rating_authority term with field_has_live_lookup set (today:
 * Fargo Rate -- see pool_tournament.fargo.inc) has a live data source
 * wired up -- any other authority (e.g. APA Equalizer) has nowhere to
 * look up a live rating from, so eligibility against it can never be
 * verified and always resolves to 'skip'.
 *
 * The threshold is a per-tournament value (see pool_tournament_tournament_
 * extra and pool_tournament_tournament_rating_validate() -- it's a
 * decision the venue makes fresh for each tournament, NOT a property of
 * the tournament_type entity, since the same fargo_limit(_handicapped)
 * type gets reused across many tournaments with different thresholds),
 * so callers pass it in directly rather than this function looking it up
 * itself.
 *
 * @param object $player
 *   A player entity.
 * @param object|NULL $rating_authority
 *   The tournament's chosen rating_authority taxonomy term, or NULL if
 *   none is set.
 * @param string|int|NULL $threshold
 *   The tournament's rating threshold in that authority's scale, or NULL
 *   if none is set (e.g. the tournament is plain 'handicapped', which has
 *   no ceiling).
 *
 * @return array|FALSE
 *   FALSE if the rating service itself is unreachable -- see
 *   _pool_tournament_fargo_request(); callers running a batch across many
 *   players must treat this as a hard-stop-the-whole-batch signal, not a
 *   single-player failure, since a down service can't verify anyone.
 *   Otherwise an array:
 *     - 'status': 'eligible', 'ineligible', or 'skip'. 'skip' covers "no
 *       live data source for this authority," "no member_id on file," and
 *       "member_id on file, but the authority has no record for it" --
 *       either way eligibility can't be verified, so the player is
 *       neither auto-included nor auto-excluded.
 *     - 'rating': the fresh rating if found, else NULL.
 *     - 'threshold': the threshold passed in, normalized to int|NULL.
 */
function pool_tournament_rating_eligibility($player, $rating_authority, $threshold) {
  $threshold = ($threshold !== NULL && $threshold !== '') ? (int) $threshold : NULL;

  if (!$rating_authority || empty($rating_authority->field_has_live_lookup[LANGUAGE_NONE][0]['value'])) {
    return array('status' => 'skip', 'rating' => NULL, 'threshold' => $threshold);
  }

  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.fargo');
  $rating_raw = pool_tournament_fargo_current_rating($player);

  if ($rating_raw === FALSE) {
    // Service down -- hard stop, not a per-player skip.
    return FALSE;
  }

  $rating = ($rating_raw !== NULL) ? (int) $rating_raw : NULL;

  if ($rating === NULL || $threshold === NULL) {
    // No member_id, Fargo has no record for it, or no threshold
    // configured -- can't verify either way.
    return array('status' => 'skip', 'rating' => $rating, 'threshold' => $threshold);
  }

  return array(
    'status'    => ($rating <= $threshold) ? 'eligible' : 'ineligible',
    'rating'    => $rating,
    'threshold' => $threshold,
  );
}

/**
 * Ad-hoc tournament search: every published, upcoming/open tournament node
 * matching a preference map -- unlike pool_tournament_tournaments_page(),
 * which filters by a logged-in player's *saved* preferences, this takes
 * the preference map directly, so it works for a search the player is
 * free to tweak without touching what's actually saved (see
 * pool_tournament_find_tournaments_form() in pool_tournament.forms.inc).
 *
 * @param array $prefs
 *   Same shape as _pool_tournament_player_preferences_load() -- preference_
 *   type => array of preferred entity IDs.
 *
 * @return object[]
 *   Matching tournament nodes (loaded, with Field API values attached),
 *   keyed by nid, ordered by tournament date ascending.
 */
function _pool_tournament_find_matching_tournaments(array $prefs) {
  $query = db_select('node', 'n')
    ->fields('n', array('nid'))
    ->condition('n.type', 'tournament')
    ->condition('n.status', 1);

  // Upcoming/open only -- this ad-hoc search is explicitly scoped that
  // way (not past/completed tournaments), unlike the plain /tournaments
  // listing, which doesn't filter by date at all.
  $open_alias = $query->leftJoin('field_data_field_registration_open', 'ro',
    "%alias.entity_id = n.nid AND %alias.entity_type = 'node' AND %alias.deleted = 0");
  $query->condition($open_alias . '.field_registration_open_value', 1);
  $date_alias = $query->leftJoin('field_data_field_tournament_date', 'td',
    "%alias.entity_id = n.nid AND %alias.entity_type = 'node' AND %alias.deleted = 0");
  $query->condition($date_alias . '.field_tournament_date_value', REQUEST_TIME, '>=');

  _pool_tournament_apply_preference_filter($query, $prefs);

  $nids = $query->orderBy($date_alias . '.field_tournament_date_value', 'ASC')
    ->execute()
    ->fetchCol();

  return $nids ? node_load_multiple($nids) : array();
}

/**
 * Ad-hoc player search: every player whose saved preferences match a
 * hypothetical (not-yet-created) tournament's parameters -- the reverse
 * direction from _pool_tournament_find_matching_tournaments(), for a TD/TA
 * deciding what parameters would draw the most players before actually
 * creating a tournament (see pool_tournament_find_players_form() in
 * pool_tournament.forms.inc).
 *
 * @param array $params
 *   Same shape pool_tournament_tournament_node_params() produces --
 *   preference_type => a single entity ID, or NULL/absent if that
 *   dimension isn't specified for this hypothetical.
 *
 * @return object[]
 *   Matching player entities, keyed by player_id.
 */
function _pool_tournament_find_matching_players(array $params) {
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.forms');

  $matches = array();
  $player_ids = db_select('pool_tournament_player', 'p')
    ->fields('p', array('player_id'))
    ->execute()
    ->fetchCol();

  foreach ($player_ids as $player_id) {
    $prefs = _pool_tournament_player_preferences_load($player_id);
    if (pool_tournament_preferences_match($prefs, $params)) {
      $player = pool_tournament_player_load($player_id);
      if ($player) {
        $matches[$player_id] = $player;
      }
    }
  }

  return $matches;
}

/**
 * Notifies every player whose preferences match a newly-created tournament.
 * Called from pool_tournament_node_insert() -- never on update, so editing
 * an existing tournament doesn't re-notify anyone.
 *
 * For a fargo_limit(_handicapped) tournament type, players are additionally
 * filtered by a live eligibility check; a fresh rating obtained during that
 * check is written back to the player's durable fargo_rating column, since
 * it's already been fetched and matching players are exactly the ones worth
 * keeping current. Players who don't match aren't looked up at all -- no
 * Fargo API call is made on their behalf.
 *
 * @param object $node
 *   A newly-inserted tournament node, with its Field API values attached.
 *
 * @return array
 *   Counts for logging/testing: 'notified', 'ineligible', 'no_match', and
 *   'aborted' (TRUE if a down rating service cut the batch short -- see
 *   pool_tournament_rating_eligibility()).
 */
function pool_tournament_notify_matching_players($node) {
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.forms');

  $params = pool_tournament_tournament_node_params($node);

  // The threshold lives per-tournament (pool_tournament_tournament_extra),
  // not on the tournament_type entity -- see pool_tournament_rating_
  // eligibility()'s docblock. Its mere presence is the gate for whether to
  // even attempt a live eligibility check at all: plain 'handicapped' sets
  // a rating_authority but no threshold (nothing to exclude anyone
  // against), only fargo_limit(_handicapped) sets both (pool_tournament_
  // tournament_rating_validate() enforces this) -- no need to separately
  // load/check the tournament_type here.
  $extra = db_select('pool_tournament_tournament_extra', 'e')
    ->fields('e', array('rating_authority_id', 'rating_threshold'))
    ->condition('nid', $node->nid)
    ->execute()
    ->fetchObject();
  $threshold = $extra ? $extra->rating_threshold : NULL;
  $has_threshold = ($threshold !== NULL && $threshold !== '');
  $rating_authority = ($has_threshold && !empty($extra->rating_authority_id))
    ? taxonomy_term_load($extra->rating_authority_id)
    : NULL;

  $summary = array('notified' => 0, 'ineligible' => 0, 'no_match' => 0, 'aborted' => FALSE);

  $player_ids = db_select('pool_tournament_player', 'p')
    ->fields('p', array('player_id'))
    ->execute()
    ->fetchCol();

  foreach ($player_ids as $player_id) {
    $player = pool_tournament_player_load($player_id);
    if (!$player) {
      continue;
    }

    $prefs = _pool_tournament_player_preferences_load($player_id);
    if (!pool_tournament_preferences_match($prefs, $params)) {
      $summary['no_match']++;
      continue;
    }

    $rating = NULL;
    if ($has_threshold) {
      $eligibility = pool_tournament_rating_eligibility($player, $rating_authority, $threshold);
      if ($eligibility === FALSE) {
        // Service down -- can't verify anyone else either. Stop rather
        // than silently treating the rest of the batch as ineligible.
        watchdog('pool_tournament',
          'Tournament @nid notification batch aborted: Fargo service unreachable.',
          array('@nid' => $node->nid), WATCHDOG_ERROR);
        $summary['aborted'] = TRUE;
        return $summary;
      }
      if ($eligibility['status'] === 'ineligible') {
        $summary['ineligible']++;
        continue;
      }
      // 'eligible' or 'skip' (can't verify) both proceed to notification --
      // skip means neither auto-included nor auto-excluded, and excluding
      // someone from a notification on unverifiable data is the wrong
      // direction to err in.
      $rating = $eligibility['rating'];
    }

    if ($rating !== NULL && (string) $rating !== (string) $player->fargo_rating) {
      $player->fargo_rating = $rating;
      $player->save();
    }

    _pool_tournament_notify_player($player, $node);
    $summary['notified']++;
  }

  return $summary;
}

/**
 * Sends a single player's new-tournament-match notification.
 *
 * Stub -- actual email content/template is deferred until the player and
 * tournament logic it depends on is working end to end. For now this just
 * logs what would have been sent, so the matching/eligibility pipeline
 * feeding it can be exercised and verified on its own.
 */
function _pool_tournament_notify_player($player, $node) {
  watchdog('pool_tournament',
    'Would notify player @label (id @pid) about new tournament "@title" (nid @nid).',
    array(
      '@label' => $player->label,
      '@pid'   => $player->id(),
      '@title' => $node->title,
      '@nid'   => $node->nid,
    ));
}
