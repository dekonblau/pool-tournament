<?php
/**
 * @file
 * Tournament roster: player registrations, each with a point-in-time
 * Fargo rating snapshot, and (since 2026-12-04) minimal TD-assigned
 * partners/team groups.
 *
 * A registration is a weak entity -- no identity of its own, no bundles,
 * just a fact keyed by (nid, player_id): this player signed up for this
 * tournament at this time, with their Fargo rating as of that moment. The
 * snapshot is captured once and never updated afterward even if the
 * player's live rating later changes -- it's a historical record (e.g. for
 * auditing a fargo_limit tournament's eligibility after the fact), not a
 * live value. Use pool_tournament_rating_eligibility() for live checks.
 *
 * group_id links a registration to a pool_tournament_group row -- see the
 * "Groups" section below. Deliberately minimal: TD/admin-assigned only, via
 * the roster page in this file. No self-service pairing, no "interested
 * player" pool, no Fargo-budget search, no team-sum rating cap -- those
 * remain parked exactly as described in memory (the fuller design was
 * explicitly not built this pass, by the site owner's own choice).
 */

/**
 * Registers a player for a tournament, capturing a fresh Fargo rating
 * snapshot. Re-registering (e.g. after withdrawing, or being re-added to a
 * different group) refreshes the snapshot, the timestamp, and the group.
 *
 * @param int $nid
 *   Tournament node ID.
 * @param int $player_id
 *   Player entity ID.
 * @param int|NULL $group_id
 *   FK to pool_tournament_group, or NULL for no group (always the case for
 *   self-service registration and for bundle singles).
 *
 * @return object|FALSE
 *   The registration record (see pool_tournament_registration_load()), or
 *   FALSE if $nid isn't a tournament node or $player_id doesn't load.
 */
function pool_tournament_register_player($nid, $player_id, $group_id = NULL) {
  $node = node_load($nid);
  if (!$node || $node->type !== 'tournament') {
    return FALSE;
  }
  $player = pool_tournament_player_load($player_id);
  if (!$player) {
    return FALSE;
  }

  // If this player is moving to a different group (or out of one), the
  // group they're leaving needs its RP/member-count kept consistent --
  // same cleanup pool_tournament_unregister_player() does, just triggered
  // by a move instead of a removal.
  $existing = pool_tournament_registration_load($nid, $player_id);
  $old_group_id = $existing ? $existing->group_id : NULL;

  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.fargo');
  $rating = pool_tournament_fargo_current_rating($player);
  // Best-effort snapshot -- registration succeeds either way; a down
  // Fargo service or a player with no member_id on file just means an
  // empty snapshot, not a failed registration.
  $snapshot = ($rating === FALSE) ? NULL : $rating;

  db_merge('pool_tournament_registration')
    ->key(array('nid' => $nid, 'player_id' => $player_id))
    ->fields(array(
      'fargo_rating_snapshot' => $snapshot,
      'registered' => REQUEST_TIME,
      'group_id' => $group_id,
    ))
    ->execute();

  if ($old_group_id && (int) $old_group_id !== (int) $group_id) {
    _pool_tournament_group_prune($old_group_id, $player_id);
  }

  return pool_tournament_registration_load($nid, $player_id);
}

/**
 * Removes a player's registration for a tournament. If they were in a
 * group, keeps that group consistent -- promotes the earliest-remaining
 * member to RP if the removed player was the RP, or deletes the group
 * entirely if no members remain (see _pool_tournament_group_prune()).
 * Shared by both self-service withdrawal and TD/admin roster removal, so
 * neither path can skip this cleanup.
 *
 * @return bool
 *   TRUE if a registration existed and was removed, FALSE if there was
 *   nothing to remove.
 */
function pool_tournament_unregister_player($nid, $player_id) {
  $reg = pool_tournament_registration_load($nid, $player_id);
  $group_id = $reg ? $reg->group_id : NULL;

  $deleted = db_delete('pool_tournament_registration')
    ->condition('nid', $nid)
    ->condition('player_id', $player_id)
    ->execute();

  if ($deleted && $group_id) {
    _pool_tournament_group_prune($group_id, $player_id);
  }

  return (bool) $deleted;
}

/**
 * Loads a single registration record.
 *
 * @return object|FALSE
 */
function pool_tournament_registration_load($nid, $player_id) {
  return db_select('pool_tournament_registration', 'r')
    ->fields('r')
    ->condition('nid', $nid)
    ->condition('player_id', $player_id)
    ->execute()
    ->fetchObject();
}

/**
 * Loads every registration for a tournament, earliest first.
 *
 * @param int $nid
 *   Tournament node ID.
 *
 * @return object[]
 *   Registration records keyed by player_id.
 */
function pool_tournament_tournament_registrations($nid) {
  return db_select('pool_tournament_registration', 'r')
    ->fields('r')
    ->condition('nid', $nid)
    ->orderBy('registered', 'ASC')
    ->execute()
    ->fetchAllAssoc('player_id');
}

// ---------------------------------------------------------------------------
// Access control
// ---------------------------------------------------------------------------

/**
 * Whether a tournament is "in play" -- once TRUE, self-service
 * registration/withdrawal is blocked; only the TD/an admin may still
 * modify the roster (see pool_tournament_tournament_td_access()).
 */
function pool_tournament_tournament_in_play($nid) {
  $in_play = db_select('pool_tournament_tournament_extra', 'e')
    ->fields('e', array('in_play'))
    ->condition('nid', $nid)
    ->execute()
    ->fetchField();
  return $in_play ? TRUE : FALSE;
}

/**
 * Returns a tournament's assigned Tournament Director uid, or FALSE/NULL
 * if none is set -- shared by every TD-related access/conflict check
 * below instead of each repeating the same query.
 */
function _pool_tournament_tournament_td_uid($nid) {
  return db_select('pool_tournament_tournament_extra', 'e')
    ->fields('e', array('td_uid'))
    ->condition('nid', $nid)
    ->execute()
    ->fetchField();
}

/**
 * Whether the current user is this tournament's assigned TD, or a site
 * admin acting as one. Gates both the "Tournament in Play" toggle and
 * roster management, regardless of in_play state -- the TD retains full
 * control throughout, only self-service is ever blocked.
 */
function pool_tournament_tournament_td_access($node) {
  if (!is_object($node) || $node->type !== 'tournament') {
    return FALSE;
  }
  if (user_access('administer pool tournament')) {
    return TRUE;
  }
  global $user;
  $td_uid = _pool_tournament_tournament_td_uid($node->nid);
  return $td_uid && ((int) $td_uid === (int) $user->uid);
}

/**
 * Whether the current user may self-register/withdraw: must be a
 * tournament node, registration must actually be open (a trial-balloon
 * tournament with "Do not open registration yet" checked doesn't accept
 * self-registration even though it isn't "in play" either), not yet in
 * play, the user must have a linked player record, and -- per the site
 * owner's explicit decision (2026-10-29) -- the user must not be this
 * tournament's assigned TD. A TD may be a player elsewhere, just never on
 * a tournament they're directing; this is a hard block, not a warning.
 */
function pool_tournament_registration_self_access($node) {
  if (!is_object($node) || $node->type !== 'tournament') {
    return FALSE;
  }
  if (!_pool_tournament_registration_is_open($node)) {
    return FALSE;
  }
  if (pool_tournament_tournament_in_play($node->nid)) {
    return FALSE;
  }
  global $user;
  $td_uid = _pool_tournament_tournament_td_uid($node->nid);
  if ($td_uid && (int) $td_uid === (int) $user->uid) {
    return FALSE;
  }
  return (bool) pool_tournament_player_for_user($user->uid);
}

// ---------------------------------------------------------------------------
// Self-service register/withdraw
// ---------------------------------------------------------------------------

/**
 * Single-button register/withdraw toggle for the current user's own
 * player record -- no confirm step, since this is low-stakes and freely
 * reversible up until the tournament is marked in play.
 */
function pool_tournament_registration_self_form($form, &$form_state, $node) {
  global $user;
  $player = pool_tournament_player_for_user($user->uid);
  $form_state['node']   = $node;
  $form_state['player'] = $player;

  $registered = $player ? pool_tournament_registration_load($node->nid, $player->id()) : FALSE;

  $form['description'] = array(
    '#type'   => 'item',
    '#markup' => $registered
      ? t('You are registered for %title.', array('%title' => $node->title))
      : t('You are not registered for %title.', array('%title' => $node->title)),
  );
  $form['actions'] = array('#type' => 'actions');
  $form['actions']['submit'] = array(
    '#type'  => 'submit',
    '#value' => $registered ? t('Withdraw') : t('Register'),
  );
  return $form;
}

function pool_tournament_registration_self_form_submit($form, &$form_state) {
  $node   = $form_state['node'];
  $player = $form_state['player'];

  $registered = pool_tournament_registration_load($node->nid, $player->id());
  if ($registered) {
    pool_tournament_unregister_player($node->nid, $player->id());
    backdrop_set_message(t('You have withdrawn from %title.', array('%title' => $node->title)));
  }
  else {
    pool_tournament_register_player($node->nid, $player->id());
    backdrop_set_message(t('You are registered for %title.', array('%title' => $node->title)));
  }
  $form_state['redirect'] = 'node/' . $node->nid;
}

// ---------------------------------------------------------------------------
// Groups (minimal TD-assigned partners/team pairing)
// ---------------------------------------------------------------------------

/**
 * The exact group size a tournament's player_type requires, or NULL if
 * this tournament has no grouping concept at all (bundle singles, or no
 * player_type selected yet). partners is always 2 (player_type.max_players,
 * fixed); team uses the per-tournament team_size already entered on
 * pool_tournament_tournament_extra -- NULL there (not yet set) means size
 * validation is skipped rather than blocking, since the tournament form's
 * own validation already requires team_size for bundle team before the
 * tournament can be saved in the first place.
 */
function _pool_tournament_group_target_size($node) {
  $player_type_id = isset($node->field_player_type_id[LANGUAGE_NONE][0]['value'])
    ? $node->field_player_type_id[LANGUAGE_NONE][0]['value']
    : NULL;
  if (!$player_type_id) {
    return NULL;
  }
  $player_type = pool_tournament_player_type_load($player_type_id);
  if (!$player_type || $player_type->bundle() === 'singles') {
    return NULL;
  }
  if ($player_type->bundle() === 'partners') {
    return (int) $player_type->max_players;
  }
  // team
  $team_size = db_select('pool_tournament_tournament_extra', 'e')
    ->fields('e', array('team_size'))
    ->condition('nid', $node->nid)
    ->execute()
    ->fetchField();
  return ($team_size !== FALSE && $team_size !== NULL) ? (int) $team_size : NULL;
}

/**
 * Every group on a tournament, each annotated with ->member_count -- used
 * to build the roster add form's "join existing group" options and the
 * roster page's Group column.
 */
function _pool_tournament_tournament_groups($nid) {
  $groups = db_select('pool_tournament_group', 'g')
    ->fields('g')
    ->condition('nid', $nid)
    ->orderBy('group_id', 'ASC')
    ->execute()
    ->fetchAllAssoc('group_id');
  foreach ($groups as $group_id => $group) {
    $group->member_count = (int) db_select('pool_tournament_registration', 'r')
      ->condition('group_id', $group_id)
      ->countQuery()
      ->execute()
      ->fetchField();
  }
  return $groups;
}

function _pool_tournament_group_load($group_id) {
  return db_select('pool_tournament_group', 'g')
    ->fields('g')
    ->condition('group_id', $group_id)
    ->execute()
    ->fetchObject();
}

/**
 * Loads the Player entities currently registered to a group.
 */
function _pool_tournament_group_members($group_id) {
  $player_ids = db_select('pool_tournament_registration', 'r')
    ->fields('r', array('player_id'))
    ->condition('group_id', $group_id)
    ->orderBy('registered', 'ASC')
    ->execute()
    ->fetchCol();
  return $player_ids ? entity_load_multiple('player', $player_ids) : array();
}

function _pool_tournament_group_create($nid, $responsible_player_id) {
  return db_insert('pool_tournament_group')
    ->fields(array(
      'nid'                   => $nid,
      'responsible_player_id' => $responsible_player_id,
      'created'               => REQUEST_TIME,
    ))
    ->execute();
}

/**
 * Keeps a group consistent after $removed_player_id leaves it (removed
 * from the roster, or moved to a different group): promotes the earliest-
 * remaining member to RP if the RP themselves just left, or deletes the
 * now-empty group if no members remain. A group's RP is therefore always
 * valid as long as the group has any members at all.
 */
function _pool_tournament_group_prune($group_id, $removed_player_id) {
  $group = _pool_tournament_group_load($group_id);
  if (!$group) {
    return;
  }
  $remaining = db_select('pool_tournament_registration', 'r')
    ->fields('r', array('player_id'))
    ->condition('group_id', $group_id)
    ->orderBy('registered', 'ASC')
    ->execute()
    ->fetchCol();

  if (empty($remaining)) {
    db_delete('pool_tournament_group')->condition('group_id', $group_id)->execute();
    return;
  }
  if ((int) $group->responsible_player_id === (int) $removed_player_id) {
    db_update('pool_tournament_group')
      ->fields(array('responsible_player_id' => reset($remaining)))
      ->condition('group_id', $group_id)
      ->execute();
  }
}

/**
 * Whether two genders form a valid Mixed-format pairing: exactly one male
 * and one female. NULL and 'unspecified' are both "not eligible," matching
 * the semantics documented on player.gender.
 */
function _pool_tournament_mixed_pair_valid($gender_a, $gender_b) {
  $valid = array('male', 'female');
  if (!in_array($gender_a, $valid, TRUE) || !in_array($gender_b, $valid, TRUE)) {
    return FALSE;
  }
  return $gender_a !== $gender_b;
}

// ---------------------------------------------------------------------------
// TD/admin roster management
// ---------------------------------------------------------------------------

/**
 * Roster page: current registrations plus an add-player form. Available
 * to the TD/admin regardless of in_play state.
 */
function pool_tournament_tournament_roster_page($node) {
  $build = array();
  $build['add_form'] = backdrop_get_form('pool_tournament_roster_add_form', $node);

  $registrations = pool_tournament_tournament_registrations($node->nid);
  $target_size   = _pool_tournament_group_target_size($node);
  $rows = array();
  foreach ($registrations as $player_id => $reg) {
    $player = pool_tournament_player_load($player_id);
    $row = array(
      $player ? check_plain($player->label) : t('(deleted player)'),
      check_plain($reg->fargo_rating_snapshot),
      format_date($reg->registered, 'short'),
    );
    if ($target_size !== NULL) {
      $group_label = '';
      if (!empty($reg->group_id)) {
        $group = _pool_tournament_group_load($reg->group_id);
        $is_rp = $group && (int) $group->responsible_player_id === (int) $player_id;
        $group_label = t('Group @id', array('@id' => $reg->group_id)) . ($is_rp ? ' ' . t('(RP)') : '');
      }
      $row[] = $group_label;
    }
    $row[] = l(t('Remove'), 'node/' . $node->nid . '/roster/' . $player_id . '/remove');
    $rows[] = $row;
  }
  $header = array(t('Player'), t('Fargo (at registration)'), t('Registered'));
  if ($target_size !== NULL) {
    $header[] = t('Group');
  }
  $header[] = t('Operations');
  $build['table'] = array(
    '#markup' => theme('table', array(
      'header' => $header,
      'rows'   => $rows,
      'empty'  => t('No players registered yet.'),
    )),
  );
  return $build;
}

function pool_tournament_roster_add_form($form, &$form_state, $node) {
  $form_state['node'] = $node;
  $options = array('' => t('- Select -'));
  foreach (entity_load_multiple('player') as $player) {
    $options[$player->id()] = check_plain($player->label());
  }
  $form['player_id'] = array(
    '#type'     => 'select',
    '#title'    => t('Add player'),
    '#options'  => $options,
    '#required' => TRUE,
  );

  // Partners/team tournaments need their registrations grouped together;
  // singles has no grouping concept at all (the field is simply absent).
  $target_size = _pool_tournament_group_target_size($node);
  if ($target_size !== NULL) {
    $group_options = array('' => t('- New group -'));
    foreach (_pool_tournament_tournament_groups($node->nid) as $group_id => $group) {
      if ($group->member_count >= $target_size) {
        continue;
      }
      $rp = pool_tournament_player_load($group->responsible_player_id);
      $group_options[$group_id] = t('Group with @rp (@count/@size)', array(
        '@rp'    => $rp ? $rp->label : t('(unknown)'),
        '@count' => $group->member_count,
        '@size'  => $target_size,
      ));
    }
    $form['group_id'] = array(
      '#type'        => 'select',
      '#title'       => t('Group'),
      '#options'     => $group_options,
      '#description' => t('Partners/team registrations must be grouped together -- pick an existing group with an open slot, or start a new one.'),
    );
  }

  $form['actions'] = array('#type' => 'actions');
  $form['actions']['submit'] = array('#type' => 'submit', '#value' => t('Add to roster'));
  $form['#validate'][] = 'pool_tournament_roster_add_form_validate';
  return $form;
}

/**
 * Blocks adding this tournament's assigned TD to its own roster as a
 * player (hard block, see pool_tournament_registration_self_access()), and
 * -- when this tournament groups registrations -- validates the selected
 * group's size and (for a Mixed partners tournament) gender composition.
 */
function pool_tournament_roster_add_form_validate($form, &$form_state) {
  $node   = $form_state['node'];
  $player = pool_tournament_player_load($form_state['values']['player_id']);

  if ($player && !empty($player->uid)) {
    $td_uid = _pool_tournament_tournament_td_uid($node->nid);
    if ($td_uid && (int) $td_uid === (int) $player->uid) {
      form_set_error('player_id', t('%label is the Tournament Director for this tournament and cannot also be registered as a player.', array('%label' => $player->label)));
    }
  }

  if (!$player || !isset($form['group_id'])) {
    // Nothing further to validate -- either the player itself is invalid
    // (already flagged by #required), or this is a singles tournament
    // with no grouping concept at all.
    return;
  }

  $selected = $form_state['values']['group_id'];
  if ($selected === '') {
    // Starting a brand new group is always valid size-wise (a group of 1).
    return;
  }

  $group = _pool_tournament_group_load($selected);
  if (!$group) {
    form_set_error('group_id', t('That group no longer exists.'));
    return;
  }
  $members     = _pool_tournament_group_members($selected);
  $target_size = _pool_tournament_group_target_size($node);

  if ($target_size !== NULL && count($members) >= $target_size) {
    form_set_error('group_id', t('That group is already full (@size players).', array('@size' => $target_size)));
    return;
  }

  // Mixed composition check -- only on the exact transition to size 2 for
  // a partners tournament with the Mixed checkbox set (Mixed never applies
  // to team or singles, per the existing per-tournament rules).
  $player_type_id = isset($node->field_player_type_id[LANGUAGE_NONE][0]['value'])
    ? $node->field_player_type_id[LANGUAGE_NONE][0]['value'] : NULL;
  $player_type = $player_type_id ? pool_tournament_player_type_load($player_type_id) : NULL;
  $is_mixed = (bool) db_select('pool_tournament_tournament_extra', 'e')
    ->fields('e', array('mixed'))
    ->condition('nid', $node->nid)
    ->execute()
    ->fetchField();

  if ($player_type && $player_type->bundle() === 'partners' && $is_mixed && (count($members) + 1) === 2) {
    $other = reset($members);
    if (!_pool_tournament_mixed_pair_valid($other->gender, $player->gender)) {
      form_set_error('group_id', t('Mixed pairing requires one male and one female player -- a same-gender pair, or a player with no gender/"unspecified" on file, is not eligible.'));
    }
  }
}

function pool_tournament_roster_add_form_submit($form, &$form_state) {
  $node      = $form_state['node'];
  $player_id = $form_state['values']['player_id'];

  $group_id = NULL;
  if (isset($form['group_id'])) {
    $selected = $form_state['values']['group_id'];
    $group_id = ($selected === '') ? _pool_tournament_group_create($node->nid, $player_id) : (int) $selected;
  }

  pool_tournament_register_player($node->nid, $player_id, $group_id);
  $player = pool_tournament_player_load($player_id);
  backdrop_set_message(t('%label added to the roster.', array('%label' => $player ? $player->label : $player_id)));
  $form_state['redirect'] = 'node/' . $node->nid . '/roster';
}

/**
 * Confirm form for removing a player from a tournament's roster.
 */
function pool_tournament_roster_remove_form($form, &$form_state, $node, $player_id) {
  $player = pool_tournament_player_load($player_id);
  $form_state['node']      = $node;
  $form_state['player_id'] = $player_id;
  return confirm_form($form,
    t('Remove %label from this tournament?', array('%label' => $player ? $player->label : $player_id)),
    'node/' . $node->nid . '/roster',
    t('This will delete their registration record for this tournament.'),
    t('Remove'), t('Cancel')
  );
}

function pool_tournament_roster_remove_form_submit($form, &$form_state) {
  $node      = $form_state['node'];
  $player_id = $form_state['player_id'];
  pool_tournament_unregister_player($node->nid, $player_id);
  backdrop_set_message(t('Removed from the roster.'));
  $form_state['redirect'] = 'node/' . $node->nid . '/roster';
}

// ---------------------------------------------------------------------------
// "Tournament in Play" toggle
// ---------------------------------------------------------------------------

/**
 * TD/admin confirm form toggling the "Tournament in Play" flag. Setting it
 * blocks self-service registration/withdrawal; unsetting it reopens them.
 * The TD/admin's own ability to modify the roster via
 * pool_tournament_tournament_roster_page() is never affected either way.
 */
function pool_tournament_tournament_in_play_form($form, &$form_state, $node) {
  $form_state['node'] = $node;
  $in_play = pool_tournament_tournament_in_play($node->nid);

  if ($in_play) {
    return confirm_form($form,
      t('Reopen registration for %title?', array('%title' => $node->title)),
      'node/' . $node->nid,
      t('Players will be able to self-register and withdraw again.'),
      t('Reopen registration'), t('Cancel')
    );
  }
  return confirm_form($form,
    t('Mark %title as in play?', array('%title' => $node->title)),
    'node/' . $node->nid,
    t('Players will no longer be able to self-register or withdraw -- only you (or an admin) will be able to modify the roster from here on.'),
    t('Mark in play'), t('Cancel')
  );
}

function pool_tournament_tournament_in_play_form_submit($form, &$form_state) {
  $node        = $form_state['node'];
  $was_in_play = pool_tournament_tournament_in_play($node->nid);
  db_merge('pool_tournament_tournament_extra')
    ->key(array('nid' => $node->nid))
    ->fields(array('in_play' => $was_in_play ? 0 : 1))
    ->execute();
  backdrop_set_message($was_in_play
    ? t('Registration reopened for %title.', array('%title' => $node->title))
    : t('%title marked as in play.', array('%title' => $node->title)));
  $form_state['redirect'] = 'node/' . $node->nid;
}
