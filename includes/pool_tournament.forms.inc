<?php
/**
 * @file
 * Entity CRUD forms and player preference form.
 */

// ---------------------------------------------------------------------------
// Player forms
// ---------------------------------------------------------------------------

/**
 * Player add/edit form.
 */
function pool_tournament_player_form($form, &$form_state, $player) {
  $form_state['player'] = $player;

  $form['label'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Full Name'),
    '#default_value' => $player->label,
    '#required'      => TRUE,
  );

  // Link to a Backdrop user account (optional) -- the account's own
  // username, which is the person's own choice of name or nickname,
  // intentionally independent of Full Name above (which tracks the
  // Fargo-matched name instead).
  $form['uid'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Backdrop User Account'),
    '#description'   => t('Enter a username to link this player to a Backdrop user account (optional).'),
    '#default_value' => $player->uid ? _pool_tournament_uid_to_name($player->uid) : '',
    '#autocomplete_path' => 'user/autocomplete',
  );

  // Only offered when this player has no linked account yet -- the
  // reverse of admin/people/create's "check Pool Player role" ->
  // player/add flow (pool_tournament_user_register_pool_player_submit()
  // in pool_tournament.module): create the account from here instead.
  // When checked, the Backdrop User Account field above is reinterpreted
  // as the desired *new* username rather than a lookup query -- see
  // pool_tournament_player_form_validate()/_submit().
  if (empty($player->uid)) {
    $form['create_account'] = array(
      '#type'        => 'checkbox',
      '#title'       => t('Create a Backdrop user account for this player'),
      '#description' => t('Creates a new account using the username above and the email below, grants it the Pool Player role, and links it to this player.'),
    );
    $form['new_account_email'] = array(
      '#type'    => 'textfield',
      '#title'   => t('Email'),
      '#states'  => array(
        'visible' => array(':input[name="create_account"]' => array('checked' => TRUE)),
      ),
    );
  }

  // Positioned here (between the account fields above and Gender below)
  // rather than down in the Fargo Rate fieldset -- the lookup/clear
  // actions act on Full Name/Member ID, so they belong right after
  // identifying who the player/account is.
  $form['fargo_lookup'] = array(
    '#type'        => 'submit',
    '#value'       => t('Look up on Fargo Rate'),
    '#submit'      => array('pool_tournament_player_fargo_lookup_submit'),
    '#limit_validation_errors' => array(array('label'), array('member_id')),
  );
  // A prior lookup/selection leaves Member ID filled in with the found
  // readableId. Since the lookup submit handler searches by Member ID
  // first and only falls back to Full Name when it's empty, that filled-in
  // ID quietly takes over every subsequent "Look up" click -- searching
  // "kevin stanelle" a second time would actually search the specific ID
  // left over from selecting Sr., returning only Sr. again. This button
  // clears the found Fargo fields (and Full Name/Backdrop User Account,
  // and any pending candidate table) so a fresh search isn't shadowed by
  // stale data -- see pool_tournament_player_fargo_clear_submit(). Purely
  // a form-state reset: nothing is written to the database unless "Save
  // player" is clicked afterward, so this stays fully reversible.
  $form['fargo_clear'] = array(
    '#type'        => 'submit',
    '#value'       => t('Clear / new search'),
    '#submit'      => array('pool_tournament_player_fargo_clear_submit'),
    '#limit_validation_errors' => array(),
  );

  // Needed to validate a Mixed-format doubles pairing (one of each
  // gender) -- see pool_tournament_tournament_node_form_alter()'s format_
  // modifiers checkboxes. 'unspecified' and leaving this unset are both
  // treated identically (ineligible for Mixed) wherever that matters.
  $form['gender'] = array(
    '#type'          => 'radios',
    '#title'         => t('Gender'),
    '#options'       => array(
      'male'        => t('Male'),
      'female'      => t('Female'),
      'unspecified' => t('Unspecified'),
    ),
    '#default_value' => $player->gender ?: 'unspecified',
    '#description'   => t('A player set to Unspecified cannot be part of a Mixed-format doubles pairing.'),
  );

  // Saved tournament preferences -- persistent (unlike the ephemeral,
  // never-saved search at player/%id/find-tournaments), used by the
  // /tournaments listing filter and new-tournament notification matching
  // (pool_tournament_notify_matching_players()). Only meaningful once the
  // player actually exists -- nothing to have preferences for yet on a
  // brand-new, not-yet-saved player.
  if ($player->id()) {
    $current = _pool_tournament_player_preferences_load($player->id());

    $form['preferences'] = array(
      '#type'  => 'fieldset',
      '#title' => t('Tournament Preferences'),
    );
    // A preference can be set at either a base game or a specific
    // variant's level; matching (pool_tournament_preferences_match())
    // only ever compares against a tournament's single most-specific
    // tid, so a preference for the base game alone will NOT match a
    // tournament that picked a variant -- players who want any 8-Ball
    // variant need to check Bank and Last Pocket too, not just 8-Ball.
    $form['preferences']['game_types'] = array(
      '#type'          => 'checkboxes',
      '#title'         => t('Preferred Game Types'),
      '#options'       => _pool_tournament_game_type_preference_options(),
      '#default_value' => isset($current['game_type']) ? $current['game_type'] : array(),
    );
    $form['preferences']['player_types'] = array(
      '#type'          => 'checkboxes',
      '#title'         => t('Preferred Player Types'),
      '#options'       => _pool_tournament_entity_options('player_type'),
      '#default_value' => isset($current['player_type']) ? $current['player_type'] : array(),
    );
    $form['preferences']['venues'] = array(
      '#type'          => 'checkboxes',
      '#title'         => t('Preferred Venues'),
      '#options'       => _pool_tournament_venue_preference_options(),
      '#default_value' => isset($current['venue']) ? $current['venue'] : array(),
    );
    $form['preferences']['sanctioning_bodies'] = array(
      '#type'          => 'checkboxes',
      '#title'         => t('Preferred Sanctioning Bodies'),
      '#options'       => _pool_tournament_taxonomy_term_options('sanctioning_body'),
      '#default_value' => isset($current['sanctioning_body']) ? $current['sanctioning_body'] : array(),
    );
  }

  $form['fargo'] = array(
    '#type'  => 'fieldset',
    '#title' => t('Fargo Rate'),
  );
  $form['fargo']['member_id'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Member ID'),
    '#default_value' => $player->member_id,
    '#description'   => t('Fargo member ID (readableId). Leave blank and use the lookup below to auto-populate.'),
  );
  $form['fargo']['membership_id'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Membership ID'),
    '#default_value' => $player->membership_id,
    '#description'   => t("Fargo membershipId -- tied to a specific sanctioning body/league, not the player globally. Can't be used to search Fargo Rate; record-keeping only."),
  );
  $form['fargo']['fargo_rating'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Fargo Rating'),
    '#default_value' => $player->fargo_rating,
  );
  $form['fargo']['robustness'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Robustness'),
    '#default_value' => $player->robustness,
  );
  $form['fargo']['location'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Location'),
    '#default_value' => $player->location,
  );
  // A query like a common last name can match more than one person (e.g.
  // "Kevin Stanelle" matching both a Sr. and a Jr.) -- when that happens,
  // pool_tournament_player_fargo_lookup_submit() stashes every match here
  // instead of guessing, and this table lets the admin pick the right one.
  if (!empty($form_state['fargo_candidates'])) {
    $options = array();
    foreach ($form_state['fargo_candidates'] as $i => $candidate) {
      $options[$i] = array(
        'name'          => trim($candidate['firstName'] . ' ' . $candidate['lastName']),
        'location'      => isset($candidate['location']) ? $candidate['location'] : '',
        'rating'        => isset($candidate['effectiveRating']) ? $candidate['effectiveRating'] : '',
        'robustness'    => isset($candidate['robustness']) ? $candidate['robustness'] : '',
        'member_id'     => isset($candidate['readableId']) ? $candidate['readableId'] : '',
        'membership_id' => isset($candidate['membershipId']) ? $candidate['membershipId'] : '',
      );
    }
    $form['fargo']['fargo_candidates'] = array(
      '#type'     => 'tableselect',
      '#header'   => array(
        'name'          => t('Name'),
        'location'      => t('Location'),
        'rating'        => t('Rating'),
        'robustness'    => t('Robustness'),
        'member_id'     => t('Member ID'),
        'membership_id' => t('Membership ID'),
      ),
      '#options'  => $options,
      '#multiple' => FALSE,
      '#empty'    => t('No matches.'),
    );
    $form['fargo']['fargo_select'] = array(
      '#type'        => 'submit',
      '#value'       => t('Use selected match'),
      '#submit'      => array('pool_tournament_player_fargo_select_submit'),
      '#limit_validation_errors' => array(array('fargo_candidates')),
    );
  }

  // Attach field widgets (Field API fields).
  field_attach_form('player', $player, $form, $form_state);

  $form['status'] = array(
    '#type'          => 'checkbox',
    '#title'         => t('Active'),
    '#default_value' => $player->status,
  );

  $form['actions'] = array('#type' => 'actions');
  $form['actions']['submit'] = array('#type' => 'submit', '#value' => t('Save player'));
  if ($player->id()) {
    $form['actions']['delete'] = array(
      '#type'   => 'link',
      '#title'  => t('Delete'),
      '#href'   => 'player/' . $player->id() . '/delete',
      '#options' => array('attributes' => array('class' => array('button', 'button-danger'))),
    );
  }

  return $form;
}

/**
 * Fargo lookup button submit — populates fields from fargorate.com, or
 * presents a selectable list when the query matches more than one person
 * (e.g. a father and son sharing a name).
 */
function pool_tournament_player_fargo_lookup_submit($form, &$form_state) {
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.fargo');

  $query = trim($form_state['values']['member_id']);
  if (empty($query)) {
    $query = trim($form_state['values']['label']);
  }

  if (empty($query)) {
    form_set_error('label', t('Enter a player name or Fargo member ID to look up.'));
    return;
  }

  $results = pool_tournament_fargo_lookup_all($query);
  unset($form_state['fargo_candidates']);

  if ($results === FALSE) {
    // Distinct from "no match" -- the service itself didn't respond.
    backdrop_set_message(t('Could not reach the Fargo Rate service. Try again shortly.'), 'error');
  }
  elseif (empty($results)) {
    backdrop_set_message(t('No Fargo profile found for %q.', array('%q' => $query)), 'warning');
  }
  elseif (count($results) === 1) {
    _pool_tournament_fargo_apply_candidate($results[0], $form_state);
  }
  else {
    // More than one match -- don't guess, let the admin pick.
    $form_state['fargo_candidates'] = $results;
    backdrop_set_message(t('@count Fargo profiles found for %q. Select the correct one below.',
      array('@count' => count($results), '%q' => $query)));
  }

  $form_state['rebuild'] = TRUE;
}

/**
 * "Use selected match" button submit — applies whichever row was picked
 * from the candidate table built in pool_tournament_player_form().
 */
function pool_tournament_player_fargo_select_submit($form, &$form_state) {
  // #multiple is FALSE on the tableselect, so it renders as radios and
  // submits the single selected row key as a plain scalar -- not the
  // checkbox-style {key: key-or-0} array a #multiple tableselect would
  // submit. Checked with !== '' rather than empty()/isset() alone since
  // index 0 (a legitimate row) is falsy.
  $index = isset($form_state['values']['fargo_candidates']) && $form_state['values']['fargo_candidates'] !== ''
    ? $form_state['values']['fargo_candidates']
    : NULL;

  if ($index === NULL || !isset($form_state['fargo_candidates'][$index])) {
    backdrop_set_message(t('Select one of the matches before continuing.'), 'warning');
  }
  else {
    _pool_tournament_fargo_apply_candidate($form_state['fargo_candidates'][$index], $form_state);
  }

  unset($form_state['fargo_candidates']);
  $form_state['rebuild'] = TRUE;
}

/**
 * "Clear / new search" button submit -- resets Full Name, the linked
 * Backdrop User Account, the found Fargo fields, and any pending
 * candidate table, so the next "Look up" click starts a genuinely fresh
 * search instead of being shadowed by stale data (including a stale
 * Member ID -- see below). Only touches form state, not the database --
 * unlinking the account here only takes effect if "Save player" is
 * clicked afterward, same as every other field this resets.
 */
function pool_tournament_player_fargo_clear_submit($form, &$form_state) {
  foreach (array('label', 'uid', 'member_id', 'membership_id', 'fargo_rating', 'robustness', 'location') as $field) {
    $form_state['values'][$field] = '';
    // Both need clearing, not just values -- see the note in
    // _pool_tournament_fargo_apply_candidate() on why a rebuilt widget's
    // displayed value comes from $form_state['input'], not #default_value
    // or $form_state['values'].
    $form_state['input'][$field] = '';
  }
  unset($form_state['fargo_candidates']);
  backdrop_set_message(t('Cleared. Enter a new name or member ID and look up again.'));
  $form_state['rebuild'] = TRUE;
}

/**
 * Copies a single Fargo API record onto the form values and confirms it.
 *
 * Shared by the lookup submit (single-match case) and the candidate-table
 * select submit (multi-match case) so both paths populate identically.
 */
function _pool_tournament_fargo_apply_candidate(array $fargo, array &$form_state) {
  // Each button click is its own HTTP request/PHP process, so fargo.inc
  // being loaded during an earlier "Look up" submission doesn't carry over
  // to a later "Use selected match" submission -- load it here rather than
  // relying on every caller to remember to.
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.fargo');
  $mapped = pool_tournament_fargo_map_to_player($fargo);
  foreach ($mapped as $field => $value) {
    $form_state['values'][$field] = $value;
    // Textfields (and most widgets) resolve their displayed value from
    // $form_state['input'] on any rebuild, not from #default_value or
    // $form_state['values'] -- see form_type_textfield_value() in core.
    // Without also setting this, the field keeps showing whatever the user
    // last typed (or nothing) instead of the looked-up Fargo data.
    $form_state['input'][$field] = $value;
  }
  backdrop_set_message(t('Fargo profile found: @name, @loc, rating @r, robustness @rb, membership @mid.',
    array(
      '@name' => trim($fargo['firstName'] . ' ' . $fargo['lastName']),
      '@loc'  => $mapped['location'],
      '@r'    => $mapped['fargo_rating'],
      '@rb'   => $mapped['robustness'],
      '@mid'  => $mapped['membership_id'],
    )
  ));
}

/**
 * Player form validation.
 */
function pool_tournament_player_form_validate($form, &$form_state) {
  $username = trim($form_state['values']['uid']);
  $creating_account = isset($form_state['values']['create_account']) && $form_state['values']['create_account'];

  if ($creating_account) {
    // Backdrop User Account is reinterpreted as the desired *new*
    // username in this case -- validate it as one instead of looking it
    // up (see pool_tournament_player_form_submit()).
    if (empty($username)) {
      form_set_error('uid', t('Enter a username for the new account.'));
    }
    else {
      $name_error = user_validate_name($username);
      if ($name_error) {
        form_set_error('uid', $name_error);
      }
      elseif (user_load_by_name($username)) {
        form_set_error('uid', t('The username %name is already taken.', array('%name' => $username)));
      }
    }

    $email = trim($form_state['values']['new_account_email']);
    if (empty($email)) {
      form_set_error('new_account_email', t('Enter an email address for the new account.'));
    }
    elseif (!valid_email_address($email)) {
      form_set_error('new_account_email', t('%email is not a valid email address.', array('%email' => $email)));
    }
    elseif (user_load_by_mail($email)) {
      form_set_error('new_account_email', t('The email address %email is already registered.', array('%email' => $email)));
    }
  }
  else {
    // Resolve Backdrop username to uid.
    if (!empty($username)) {
      $account = user_load_by_name($username);
      if (!$account) {
        form_set_error('uid', t('User %name not found.', array('%name' => $username)));
      }
      else {
        $form_state['values']['uid'] = $account->uid;
      }
    }
    else {
      $form_state['values']['uid'] = NULL;
    }
  }

  field_attach_form_validate('player', $form_state['player'], $form, $form_state);
}

/**
 * Player form submit.
 */
function pool_tournament_player_form_submit($form, &$form_state) {
  $player = $form_state['player'];

  if (!empty($form_state['values']['create_account'])) {
    // Mirrors how admin/people/create itself creates an admin-added
    // account -- random password + the standard "an account was created
    // for you" notification, same as core's own admin user-add flow.
    // Username/email were already validated above. Backdrop's User
    // entity (unlike Drupal 7's user_save($account, $edit)) is created
    // via entity_create()+save() like any other entity, and $roles is a
    // plain list of role machine names, not rid=>rid pairs.
    $account = entity_create('user', array(
      'name'   => trim($form_state['values']['uid']),
      'mail'   => trim($form_state['values']['new_account_email']),
      'pass'   => user_password(),
      'status' => 1,
      'roles'  => array('pool_player'),
    ));
    $account->save();
    _user_mail_notify('register_admin_created', $account);
    $player->uid = $account->uid;
    backdrop_set_message(t('Created Backdrop user account %name and sent a welcome email.', array('%name' => $account->name)));
  }
  else {
    $player->uid = $form_state['values']['uid'];
  }

  $player->label      = $form_state['values']['label'];
  $player->member_id  = $form_state['values']['member_id'];
  $player->membership_id = $form_state['values']['membership_id'];
  $player->fargo_rating = $form_state['values']['fargo_rating'];
  $player->robustness = $form_state['values']['robustness'];
  $player->location   = $form_state['values']['location'];
  $player->gender     = $form_state['values']['gender'];
  $player->status     = $form_state['values']['status'];

  field_attach_submit('player', $player, $form, $form_state);
  $player->save();

  if (isset($form['preferences'])) {
    _pool_tournament_save_player_preferences($player->id(), $form_state['values']);
  }

  backdrop_set_message(t('Player %name saved.', array('%name' => $player->label)));
  $form_state['redirect'] = 'player/' . $player->id();
}

/**
 * Player delete confirm form.
 */
function pool_tournament_player_delete_form($form, &$form_state, $player) {
  $form_state['player'] = $player;
  return confirm_form($form,
    t('Delete player %name?', array('%name' => $player->label)),
    'player/' . $player->id(),
    t('All field data for this player will be permanently deleted.'),
    t('Delete'), t('Cancel')
  );
}

function pool_tournament_player_delete_form_submit($form, &$form_state) {
  $player = $form_state['player'];
  $player->delete();
  backdrop_set_message(t('Player %name deleted.', array('%name' => $player->label)));
  $form_state['redirect'] = 'players';
}

// ---------------------------------------------------------------------------
// Player preferences form
// ---------------------------------------------------------------------------

/**
 * Replaces a player's saved preference rows with a freshly-submitted set.
 * Shared by the player edit form (preferences live there now, not a
 * separate tab) and anything else that ever needs to persist them.
 *
 * @param int $player_id
 * @param array $values
 *   Keyed 'game_types'/'player_types'/'venues'/'sanctioning_bodies' --
 *   each a checkboxes element's raw submitted value (option key => key-or-0).
 */
function _pool_tournament_save_player_preferences($player_id, array $values) {
  db_delete('pool_tournament_player_preference')
    ->condition('player_id', $player_id)
    ->execute();

  $map = array(
    'game_type'        => $values['game_types'],
    'player_type'      => $values['player_types'],
    'venue'            => $values['venues'],
    'sanctioning_body' => $values['sanctioning_bodies'],
  );

  $insert = db_insert('pool_tournament_player_preference')
    ->fields(array('player_id', 'preference_type', 'entity_id'));

  $has_rows = FALSE;
  foreach ($map as $ptype => $selected) {
    foreach (array_filter($selected) as $entity_id) {
      $insert->values(array($player_id, $ptype, (int) $entity_id));
      $has_rows = TRUE;
    }
  }
  if ($has_rows) {
    $insert->execute();
  }
}

// ---------------------------------------------------------------------------
// Ad-hoc preference search (both directions)
// ---------------------------------------------------------------------------

/**
 * Ad-hoc search form for a player to find upcoming/open tournaments
 * matching a set of preferences. Pre-filled from the player's *saved*
 * preferences (same options as pool_tournament_player_preferences_form())
 * but the submit handler never writes back to them -- this is a search,
 * not an edit. Results are appended to this same form on rebuild (see the
 * submit handler), not a separate results page.
 *
 * @param object $player Player entity.
 */
function pool_tournament_find_tournaments_form($form, &$form_state, $player) {
  $form_state['player'] = $player;

  $current = isset($form_state['storage']['search_prefs'])
    ? $form_state['storage']['search_prefs']
    : _pool_tournament_player_preferences_load($player->id());

  $form['game_types'] = array(
    '#type'          => 'checkboxes',
    '#title'         => t('Game types'),
    '#options'       => _pool_tournament_game_type_preference_options(),
    '#default_value' => isset($current['game_type']) ? $current['game_type'] : array(),
  );
  $form['player_types'] = array(
    '#type'          => 'checkboxes',
    '#title'         => t('Player types'),
    '#options'       => _pool_tournament_entity_options('player_type'),
    '#default_value' => isset($current['player_type']) ? $current['player_type'] : array(),
  );
  $form['venues'] = array(
    '#type'          => 'checkboxes',
    '#title'         => t('Venues'),
    '#options'       => _pool_tournament_venue_preference_options(),
    '#default_value' => isset($current['venue']) ? $current['venue'] : array(),
  );
  $form['sanctioning_bodies'] = array(
    '#type'          => 'checkboxes',
    '#title'         => t('Sanctioning bodies'),
    '#options'       => _pool_tournament_taxonomy_term_options('sanctioning_body'),
    '#default_value' => isset($current['sanctioning_body']) ? $current['sanctioning_body'] : array(),
  );

  $form['actions'] = array('#type' => 'actions');
  $form['actions']['submit'] = array('#type' => 'submit', '#value' => t('Search'));

  if (isset($form_state['storage']['search_prefs'])) {
    $form['results'] = _pool_tournament_tournament_search_results($form_state['storage']['search_prefs']);
  }

  return $form;
}

function pool_tournament_find_tournaments_form_submit($form, &$form_state) {
  $map = array(
    'game_type'        => array_filter($form_state['values']['game_types']),
    'player_type'      => array_filter($form_state['values']['player_types']),
    'venue'            => array_filter($form_state['values']['venues']),
    'sanctioning_body' => array_filter($form_state['values']['sanctioning_bodies']),
  );
  foreach ($map as $ptype => $ids) {
    $map[$ptype] = array_values(array_map('intval', $ids));
  }
  $form_state['storage']['search_prefs'] = $map;
  $form_state['rebuild'] = TRUE;
}

/**
 * Builds the "matching tournaments" results fieldset for
 * pool_tournament_find_tournaments_form().
 */
function _pool_tournament_tournament_search_results(array $prefs) {
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.matching');
  $matches = _pool_tournament_find_matching_tournaments($prefs);

  $rows = array();
  foreach ($matches as $node) {
    $date = '—';
    if (!empty($node->field_tournament_date[LANGUAGE_NONE][0]['value'])) {
      $date = format_date($node->field_tournament_date[LANGUAGE_NONE][0]['value'], 'short');
    }
    $venue = '—';
    if (!empty($node->field_venue_id[LANGUAGE_NONE][0]['target_id'])) {
      $venue_node = node_load($node->field_venue_id[LANGUAGE_NONE][0]['target_id']);
      $venue = $venue_node ? check_plain($venue_node->title) : '—';
    }
    $game_type = '—';
    if (!empty($node->field_game_type_id[LANGUAGE_NONE][0]['tid'])) {
      $term = taxonomy_term_load($node->field_game_type_id[LANGUAGE_NONE][0]['tid']);
      $game_type = $term ? check_plain($term->name) : '—';
    }
    $rows[] = array(l($node->title, 'node/' . $node->nid), $date, $venue, $game_type);
  }

  return array(
    '#type'   => 'fieldset',
    '#title'  => t('Matching tournaments'),
    '#weight' => 10,
    'table'   => array(
      '#markup' => theme('table', array(
        'header' => array(t('Tournament'), t('Date'), t('Venue'), t('Game Type')),
        'rows'   => $rows,
        'empty'  => t('No upcoming/open tournaments match these criteria.'),
      )),
    ),
  );
}

/**
 * Ad-hoc search form for a TD/TA to find which registered players would
 * match a *hypothetical* (not-yet-created) tournament's parameters --
 * the reverse direction from pool_tournament_find_tournaments_form(),
 * for deciding what parameters would draw the most players before
 * actually creating a tournament. Single-value dropdowns, not
 * checkboxes -- a real tournament has exactly one game type/player type/
 * venue/sanctioning body, matching the shape
 * pool_tournament_tournament_node_params() produces from a real node and
 * pool_tournament_preferences_match() expects on its $params side.
 */
function pool_tournament_find_players_form($form, &$form_state) {
  $current = isset($form_state['storage']['search_params']) ? $form_state['storage']['search_params'] : array();

  $help = t('Leaving this as "- Any -" means this hypothetical tournament does not specify a value here -- a player with a <em>specific</em> preference in this category will not be counted as a match, same as how a real tournament\'s unset field already works.');

  $form['game_type'] = array(
    '#type'          => 'select',
    '#title'         => t('Game type'),
    '#options'       => array('' => t('- Any -')) + _pool_tournament_game_type_preference_options(),
    '#default_value' => isset($current['game_type']) ? $current['game_type'] : '',
    '#description'   => $help,
  );
  $form['player_type'] = array(
    '#type'          => 'select',
    '#title'         => t('Player type'),
    '#options'       => array('' => t('- Any -')) + _pool_tournament_entity_options('player_type'),
    '#default_value' => isset($current['player_type']) ? $current['player_type'] : '',
    '#description'   => $help,
  );
  $form['venue'] = array(
    '#type'          => 'select',
    '#title'         => t('Venue'),
    '#options'       => array('' => t('- Any -')) + _pool_tournament_venue_preference_options(),
    '#default_value' => isset($current['venue']) ? $current['venue'] : '',
    '#description'   => $help,
  );
  $form['sanctioning_body'] = array(
    '#type'          => 'select',
    '#title'         => t('Sanctioning body'),
    '#options'       => array('' => t('- Any -')) + _pool_tournament_taxonomy_term_options('sanctioning_body'),
    '#default_value' => isset($current['sanctioning_body']) ? $current['sanctioning_body'] : '',
    '#description'   => $help,
  );

  $form['actions'] = array('#type' => 'actions');
  $form['actions']['submit'] = array('#type' => 'submit', '#value' => t('Search'));

  if (isset($form_state['storage']['search_params'])) {
    $form['results'] = _pool_tournament_player_search_results($form_state['storage']['search_params']);
  }

  return $form;
}

function pool_tournament_find_players_form_submit($form, &$form_state) {
  $params = array();
  foreach (array('game_type', 'player_type', 'venue', 'sanctioning_body') as $ptype) {
    $params[$ptype] = ($form_state['values'][$ptype] !== '') ? (int) $form_state['values'][$ptype] : NULL;
  }
  $form_state['storage']['search_params'] = $params;
  $form_state['rebuild'] = TRUE;
}

/**
 * Builds the "matching players" results fieldset for
 * pool_tournament_find_players_form().
 */
function _pool_tournament_player_search_results(array $params) {
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.matching');
  $matches = _pool_tournament_find_matching_players($params);

  $rows = array();
  foreach ($matches as $player) {
    $rows[] = array(
      l($player->label(), 'player/' . $player->id()),
      check_plain($player->fargo_rating ?: '—'),
      check_plain($player->location ?: '—'),
    );
  }

  return array(
    '#type'   => 'fieldset',
    '#title'  => format_plural(count($matches), '1 player matches these parameters', '@count players match these parameters'),
    '#weight' => 10,
    'table'   => array(
      '#markup' => theme('table', array(
        'header' => array(t('Name'), t('Fargo Rating'), t('Location')),
        'rows'   => $rows,
        'empty'  => t('No players match these parameters.'),
      )),
    ),
  );
}

// ---------------------------------------------------------------------------
// Generic entity forms for player_type, game_type, tournament_type, venue
// ---------------------------------------------------------------------------

/**
 * Generic add/edit form for simple reference entities.
 *
 * @param string $entity_type  E.g. 'game_type'.
 * @param object $entity       Entity object (new or loaded).
 * @param string $id_key       Primary key property name, e.g. 'game_type_id'.
 * @param string $cancel_path  Path to redirect on cancel.
 */
function pool_tournament_generic_entity_form($form, &$form_state, $entity_type, $entity, $id_key, $cancel_path) {
  $form_state['entity_type'] = $entity_type;
  $form_state['entity']      = $entity;
  $form_state['id_key']      = $id_key;

  $form['label'] = array(
    '#type'          => 'textfield',
    '#title'         => t('Label'),
    '#default_value' => $entity->label,
    '#required'      => TRUE,
  );

  if (isset($entity->description)) {
    $form['description'] = array(
      '#type'          => 'textarea',
      '#title'         => t('Description'),
      '#default_value' => $entity->description,
      '#rows'          => 3,
    );
  }

  if ($entity_type === 'player_type' && isset($entity->min_players)) {
    // The allowed RANGE for this category -- e.g. singles 1-1, partners
    // 2-2 (fixed), team 3-5 (a range; the specific size for a given
    // tournament is entered per-tournament instead, see the tournament
    // node's "Team size" field / pool_tournament_tournament_extra).
    $form['min_players'] = array(
      '#type'          => 'number',
      '#title'         => t('Min players'),
      '#default_value' => $entity->min_players,
      '#min'           => 1,
      '#required'      => TRUE,
    );
    $form['max_players'] = array(
      '#type'          => 'number',
      '#title'         => t('Max players'),
      '#default_value' => $entity->max_players,
      '#min'           => 1,
      '#required'      => TRUE,
    );
  }

  // venue (now the 'venue' content type -- core's own node form builds
  // its address/city/state/zip/phone/num_tables fields, see
  // hook_form_venue_node_form_alter() for the autocomplete=off styling)
  // and sanctioning_body (now a taxonomy vocabulary -- core's own term
  // form builds its field_rulebook_url) no longer use this generic form
  // at all; only player_type still does.

  // Rating authority + threshold are NOT properties of the tournament_type
  // bundle/instance -- they're a decision the venue makes fresh for each
  // tournament it creates (the same tournament_type gets reused across
  // many tournaments with different authorities/thresholds). They live on
  // the tournament node instead -- see
  // pool_tournament_tournament_node_form_alter() and
  // pool_tournament_tournament_rating_validate() in this file.

  field_attach_form($entity_type, $entity, $form, $form_state);

  $form['actions'] = array('#type' => 'actions');
  $form['actions']['submit'] = array('#type' => 'submit', '#value' => t('Save'));
  $form['actions']['cancel'] = array(
    '#type'  => 'link',
    '#title' => t('Cancel'),
    '#href'  => $cancel_path,
  );

  return $form;
}

function pool_tournament_generic_entity_form_validate($form, &$form_state) {
  field_attach_form_validate($form_state['entity_type'], $form_state['entity'], $form, $form_state);
}

function pool_tournament_generic_entity_form_submit($form, &$form_state) {
  $entity_type = $form_state['entity_type'];
  $entity      = $form_state['entity'];
  $id_key      = $form_state['id_key'];

  $entity->label = $form_state['values']['label'];

  if (isset($entity->description)) {
    $entity->description = isset($form_state['values']['description']) ? $form_state['values']['description'] : '';
  }
  if ($entity_type === 'player_type') {
    $entity->min_players = $form_state['values']['min_players'];
    $entity->max_players = $form_state['values']['max_players'];
  }

  field_attach_submit($entity_type, $entity, $form, $form_state);
  $entity->save();

  backdrop_set_message(t('%type %label saved.', array('%type' => $entity_type, '%label' => $entity->label)));

  $path_map = array('player_type' => 'player-type');
  $base = isset($path_map[$entity_type]) ? $path_map[$entity_type] : $entity_type;
  $form_state['redirect'] = $base . '/' . $entity->id();
}

/**
 * Generic delete confirm form for the 5 ref entity types (player_type,
 * game_type, tournament_type, venue, sanctioning_body) -- mirrors
 * pool_tournament_player_delete_form().
 *
 * @param string $entity_type
 * @param object $entity
 * @param string $list_path
 *   Where to redirect after deleting (and the Cancel link's target) --
 *   e.g. 'venues' for the venue entity type.
 */
function pool_tournament_ref_entity_delete_form($form, &$form_state, $entity_type, $entity, $list_path) {
  $form_state['entity_type'] = $entity_type;
  $form_state['entity']      = $entity;
  $form_state['list_path']   = $list_path;
  return confirm_form($form,
    t('Delete %label?', array('%label' => $entity->label())),
    $list_path,
    t('This will permanently delete this record.'),
    t('Delete'), t('Cancel')
  );
}

function pool_tournament_ref_entity_delete_form_submit($form, &$form_state) {
  $entity = $form_state['entity'];
  $label  = $entity->label();
  $entity->delete();
  backdrop_set_message(t('%label deleted.', array('%label' => $label)));
  $form_state['redirect'] = $form_state['list_path'];
}

// ---------------------------------------------------------------------------
// Tournament node form alterations
// ---------------------------------------------------------------------------

/**
 * Alters the tournament node form to use entity select widgets.
 */
function pool_tournament_tournament_node_form_alter(&$form, &$form_state) {
  // Without this, every #validate/#ajax['callback'] function named below
  // (team_size_validate, rating_validate, td_uid_validate, the two ajax
  // callbacks, etc.) is only defined for the request that originally
  // built this form. hook_form_alter() -- and the module_load_include()
  // that loads this very file -- only runs when the form is actually
  // being BUILT (backdrop_build_form()); an AJAX request instead restores
  // the form straight from cache (ajax_get_form() -> form_get_cache()),
  // skipping hook_form_alter() entirely, in a fresh PHP-FPM worker that's
  // never loaded this .inc file. Confirmed live: every real AJAX request
  // against this form fataled with "Call to undefined function
  // pool_tournament_tournament_team_size_validate()" (500, no response
  // body the browser's AJAX handler could use) -- form_get_cache() only
  // re-includes files registered via form_load_include(), which this
  // form never called. This is also why the earlier field_registration_
  // open crash fix alone didn't restore visible AJAX behavior -- this is
  // a second, independent fatal on the exact same request path, only
  // reachable via a genuine separate HTTP request (every bee-eval
  // "simulated AJAX rebuild" test ran inside one PHP process where the
  // file was already require_once'd from the initial build, masking it).
  form_load_include($form_state, 'inc', 'pool_tournament', 'includes/pool_tournament.forms');

  $node = $form['#node'];
  // Once registration has ever opened, these fields become permanently
  // read-only -- changing them afterward would break the matching/
  // eligibility contract players already registered under. See
  // _pool_tournament_registration_is_open()'s docblock: this is a one-way
  // flag, so "currently open" already means "has ever been open."
  $registration_locked = !empty($node->nid) && _pool_tournament_registration_is_open($node);

  // Replace the raw integer field with a select list for this entity
  // reference. field_venue_id (entityreference) and field_sanctioning_
  // body_id (taxonomy_term_reference) need no such override -- their
  // options_select widget already builds a real select with correct
  // labels and #element_validate via options_field_widget_form(), same as
  // field_game_type_id (handled separately below: a taxonomy term
  // reference, cascading base-game/variant radios, not a plain select).
  // field_player_type_id is the only tournament-node reference field left
  // on a plain number_integer field (player_type stays a custom entity),
  // so it's the only one still needing this manual replacement.
  // field_tournament_type_id no longer exists (see the file header comment
  // in pool_tournament.module -- replaced by the rating_cap/handicapped
  // checkboxes further down).
  foreach (array(
    'field_player_type_id' => array('entity_type' => 'player_type', 'title' => t('Player Type')),
  ) as $field_name => $info) {
    if (isset($form[$field_name])) {
      $options   = array('' => t('- Select -')) + _pool_tournament_entity_options($info['entity_type']);
      $current   = isset($form[$field_name][LANGUAGE_NONE][0]['value']['#default_value'])
        ? $form[$field_name][LANGUAGE_NONE][0]['value']['#default_value']
        : '';
      $form[$field_name][LANGUAGE_NONE][0]['value'] = array(
        '#type'          => 'select',
        '#title'         => $info['title'],
        '#options'       => $options,
        '#default_value' => $current,
        '#disabled'      => $registration_locked,
      );
    }
  }

  // field_venue_id/field_sanctioning_body_id keep their own real widget
  // (no override needed, see above), but still need the same post-
  // registration-open lock as every other field in this list -- #disabled
  // on the field's top-level wrapper cascades to its widget automatically.
  foreach (array('field_venue_id', 'field_sanctioning_body_id') as $field_name) {
    if (isset($form[$field_name])) {
      $form[$field_name]['#disabled'] = $registration_locked;
    }
  }

  // Game Type: a taxonomy term reference (see _pool_tournament_create_
  // game_type_vocabulary() in pool_tournament.install), not a custom
  // entity -- exclusive base game (radios) with an exclusive variant
  // (radios) cascading beneath it via AJAX, since the variant options
  // depend on which base game is selected (e.g. 8-Ball -> Bank, Last
  // Pocket; 9-Ball has no variant at all). The single stored value is
  // always the most specific term: the variant's tid if one was picked,
  // otherwise the base game's own tid. The real field's own widget is
  // hidden (#access => FALSE) rather than touched -- Backdrop ignores
  // submitted input for an inaccessible element and keeps its
  // #default_value instead, so pool_tournament_tournament_game_type_
  // validate() below (a #validate handler, which runs AFTER that per-
  // element processing) is free to overwrite $form_state['values'] with
  // the real chosen tid; field_attach_submit() only ever reads
  // $form_state['values'], never the render array.
  if (isset($form['field_game_type_id'])) {
    $form['field_game_type_id']['#access'] = FALSE;
  }
  $selected_game_tid = _pool_tournament_resolve_game_type_tid($form, $form_state);
  $selected_base_tid = NULL;
  if ($selected_game_tid) {
    $parents = taxonomy_term_load_parents($selected_game_tid);
    $selected_base_tid = $parents ? reset($parents)->tid : $selected_game_tid;
  }
  $game_type_weight = isset($form['field_sanctioning_body_id']['#weight']) ? $form['field_sanctioning_body_id']['#weight'] - 1 : 2;

  $form['game_type_base'] = array(
    '#type'          => 'radios',
    '#title'         => t('Game Type'),
    '#options'       => _pool_tournament_game_type_base_options(),
    '#default_value' => $selected_base_tid ?: '',
    '#disabled'      => $registration_locked,
    '#weight'        => $game_type_weight,
    '#ajax'          => array(
      'callback' => 'pool_tournament_tournament_game_type_base_ajax_callback',
      'wrapper'  => 'game-type-variant-wrapper',
    ),
  );
  $variant_options = $selected_base_tid ? _pool_tournament_game_type_variant_options($selected_base_tid) : array();
  $form['game_type_variant_wrapper'] = array(
    '#type'       => 'container',
    '#tree'       => FALSE,
    '#attributes' => array('id' => 'game-type-variant-wrapper'),
    '#weight'     => $game_type_weight + 0.5,
  );
  $form['game_type_variant_wrapper']['game_type_variant'] = array(
    '#type'          => 'radios',
    '#title'         => t('Variant'),
    '#options'       => $variant_options,
    '#default_value' => ($selected_game_tid && $selected_game_tid != $selected_base_tid) ? $selected_game_tid : '',
    '#disabled'      => $registration_locked,
    '#access'        => !empty($variant_options),
  );
  $form['#validate'][] = 'pool_tournament_tournament_game_type_validate';

  // Tournament date: same permanent lock once registration has opened.
  if (isset($form['field_tournament_date'][LANGUAGE_NONE][0]['value'])) {
    $form['field_tournament_date'][LANGUAGE_NONE][0]['value']['#disabled'] = $registration_locked;
  }

  // Bracket manager ID: system-managed (see _pool_tournament_open_
  // registration()) -- never directly editable by anyone, regardless of
  // registration state. A wrong value here would silently break the
  // BD<->BM link.
  if (isset($form['field_bracket_manager_id'][LANGUAGE_NONE][0]['value'])) {
    $form['field_bracket_manager_id'][LANGUAGE_NONE][0]['value']['#disabled'] = TRUE;
  }

  // "Do not open registration yet" -- an inverted-sense checkbox over the
  // existing field_registration_open field (list_boolean, Open=1/
  // Closed=0, defaults to Open). Checking it publishes the tournament as
  // a trial balloon: visible and commentable (players signal interest via
  // comments), but not yet synced to BM or notified to anyone. Unchecking
  // it later is the one-way trigger that opens registration for good --
  // see pool_tournament_node_update()'s transition detection. Once open,
  // this is simply disabled, forced back to unchecked by Form API (a
  // disabled element's submitted value is always forced to match its
  // #default_value, so no separate enforcement is needed).
  //
  // IMPORTANT: must start from the element options.module already built
  // (not replace it wholesale) and only override title/description/
  // default_value/disabled/weight, then swap #on_value/#off_value to
  // invert the stored sense. Replacing the element outright -- as an
  // earlier version of this code did -- drops options_field_widget_
  // validate() from #element_validate, so the raw submitted 0/1 is never
  // transposed into Field API's expected array('value' => ...) shape;
  // field_default_extract_form_values() then does unset($values['add_more'])
  // on that raw scalar and fatals with "Cannot unset offset in a non-array
  // variable". _options_form_to_storage() maps the raw checkbox value
  // straight through #on_value/#off_value (field.default.inc,
  // options.module), so swapping those two is sufficient to invert the
  // sense while keeping #element_validate/#value_key/#properties/#parents
  // intact.
  if (isset($form['field_registration_open'][LANGUAGE_NONE])) {
    $element = $form['field_registration_open'][LANGUAGE_NONE];
    $current_value = isset($element['#default_value']) ? $element['#default_value'] : 1;
    $real_on  = $element['#on_value'];
    $real_off = $element['#off_value'];
    $element['#on_value']      = $real_off;
    $element['#off_value']     = $real_on;
    $element['#title']         = t('Do not open registration yet');
    $element['#description']   = t('Publish as a trial balloon -- visible and commentable, but not accepting registration or notifying anyone yet. Unchecking this later opens registration permanently; it cannot be closed again.');
    $element['#default_value'] = $current_value ? 0 : 1;
    $element['#disabled']      = $registration_locked;
    $element['#weight']        = -5;
    $form['field_registration_open'][LANGUAGE_NONE] = $element;
  }

  // Team size lives in pool_tournament_tournament_extra, not a Field API
  // field (see _pool_tournament_save_tournament_extra()) -- only meaningful
  // when the selected player_type's min_players/max_players differ (today,
  // only bundle 'team'; singles/partners are fixed-size, nothing to enter).
  // AJAX-revealed: changing Player Type immediately shows/hides this field
  // via a wrapper div Backdrop's #ajax replaces (server-side resolution of
  // the selected ID's bundle, since the select's options are entity IDs,
  // not bundle names -- #states can't key off a resolved bundle, only a
  // raw value). Still validated server-side too
  // (pool_tournament_tournament_team_size_validate()) -- JS-driven
  // visibility is a UX nicety, not an access control boundary.
  $selected_player_type_id = _pool_tournament_resolve_selected_id($form, $form_state, 'field_player_type_id');
  $player_type_bundle = NULL;
  $player_type_min = NULL;
  $player_type_max = NULL;
  if (!empty($selected_player_type_id)) {
    $player_type = entity_load('player_type', $selected_player_type_id);
    if ($player_type) {
      $player_type_bundle = $player_type->bundle();
      $player_type_min    = $player_type->min_players;
      $player_type_max    = $player_type->max_players;
    }
  }
  $is_variable_size = ($player_type_min !== NULL && $player_type_max !== NULL && $player_type_min != $player_type_max);
  if (isset($form['field_player_type_id'][LANGUAGE_NONE][0]['value'])) {
    // Returns commands for all three dependent wrappers, not just team-
    // size-wrapper -- the rating threshold field's label (scalar vs.
    // combined cap) and the Mixed/Scotch checkboxes' availability also
    // depend on player_type. See the ajax callback itself.
    $form['field_player_type_id'][LANGUAGE_NONE][0]['value']['#ajax'] = array(
      'callback' => 'pool_tournament_tournament_player_type_ajax_callback',
      'wrapper'  => 'team-size-wrapper',
    );
  }
  $default_team_size = NULL;
  $default_mixed = NULL;
  $default_scotch = NULL;
  if (!empty($node->nid)) {
    $extra_sizing = db_select('pool_tournament_tournament_extra', 'e')
      ->fields('e', array('team_size', 'mixed', 'scotch'))
      ->condition('nid', $node->nid)
      ->execute()
      ->fetchObject();
    if ($extra_sizing) {
      $default_team_size = $extra_sizing->team_size;
      $default_mixed     = $extra_sizing->mixed;
      $default_scotch    = $extra_sizing->scotch;
    }
  }
  // Wrapped in a container (not plain #prefix/#suffix on the field itself)
  // because #access => FALSE suppresses an element's #prefix/#suffix too --
  // confirmed live: the wrapper div vanished from the rendered page
  // entirely when team_size's #access was FALSE, breaking the AJAX
  // wrapper target. The container's own #access is never set, so it (and
  // its id) always renders; only the field inside is conditionally shown.
  $form['team_size_wrapper'] = array(
    '#type'       => 'container',
    '#tree'       => FALSE,
    '#attributes' => array('id' => 'team-size-wrapper'),
    '#weight'     => isset($form['field_player_type_id']['#weight']) ? $form['field_player_type_id']['#weight'] + 1 : 0,
  );
  $form['team_size_wrapper']['team_size'] = array(
    '#type'          => 'number',
    '#title'         => t('Team size'),
    '#description'   => t('Required team size, from @min to @max for this player type.', array('@min' => $player_type_min, '@max' => $player_type_max)),
    '#default_value' => $default_team_size ?: '',
    '#min'           => $player_type_min,
    '#max'           => $player_type_max,
    '#access'        => $is_variable_size,
  );
  $form['#validate'][] = 'pool_tournament_tournament_team_size_validate';

  // Mixed/Scotch: orthogonal format modifiers, not a custom entity bundle
  // (collapsed 2026-12-04 out of player_type's old partners_mixed/
  // partners_scotch/partners_mixed_scotch bundles -- see the schema
  // comment in pool_tournament.install). Mixed (one of each gender) only
  // makes sense for a 2-player side; Scotch (players alternate shots in
  // rotation) makes sense for any multi-player side but not a single
  // player. Both are per-tournament decisions stored on
  // pool_tournament_tournament_extra, same pattern as team_size.
  $needs_mixed_option  = ($player_type_bundle === 'partners');
  $needs_scotch_option = in_array($player_type_bundle, array('partners', 'team'));
  $format_options = array();
  if ($needs_mixed_option) {
    $format_options['mixed'] = t('Mixed (one of each gender)');
  }
  if ($needs_scotch_option) {
    $format_options['scotch'] = t('Scotch (players alternate shots in rotation)');
  }
  $form['format_modifiers_wrapper'] = array(
    '#type'       => 'container',
    '#tree'       => FALSE,
    '#attributes' => array('id' => 'format-modifiers-wrapper'),
    '#weight'     => $form['team_size_wrapper']['#weight'] + 0.5,
  );
  $form['format_modifiers_wrapper']['format_modifiers'] = array(
    '#type'          => 'checkboxes',
    '#title'         => t('Format'),
    '#options'       => $format_options,
    '#default_value' => array_filter(array(
      'mixed'  => $default_mixed ? 'mixed' : 0,
      'scotch' => $default_scotch ? 'scotch' : 0,
    )),
    '#access'        => !empty($format_options),
  );
  $form['#validate'][] = 'pool_tournament_tournament_format_modifiers_validate';

  // Rating cap / Handicapped: two orthogonal eligibility modifiers --
  // collapsed 2026-12-04 out of the now-removed tournament_type entity,
  // whose 4 bundles (open/handicapped/fargo_limit/fargo_limit_handicapped)
  // were exactly these two booleans flattened into enumerated combinations.
  // Both can be checked at once for BCA/Fargo (confirmed by the site
  // owner). Neither has a stored value of its own -- whether a tournament
  // has a cap/is handicapped is fully recoverable from whether
  // rating_threshold/handicap_points_per_game are non-NULL, which is
  // exactly how the defaults below are derived.
  $default_authority_id   = NULL;
  $default_threshold      = NULL;
  $default_points_per_game = NULL;
  $default_max_game_diff   = NULL;
  if (!empty($node->nid)) {
    $extra = db_select('pool_tournament_tournament_extra', 'e')
      ->fields('e', array('rating_authority_id', 'rating_threshold', 'handicap_points_per_game', 'handicap_max_game_diff'))
      ->condition('nid', $node->nid)
      ->execute()
      ->fetchObject();
    if ($extra) {
      $default_authority_id    = $extra->rating_authority_id;
      $default_threshold       = $extra->rating_threshold;
      $default_points_per_game = $extra->handicap_points_per_game;
      $default_max_game_diff   = $extra->handicap_max_game_diff;
    }
  }

  // The entry cap is a scalar check for singles but a combined-rating
  // (sum) check for partners/team -- the field itself doesn't change,
  // but its label should say which, so the form doesn't claim an
  // individual limit when it's actually a team/pair total. (The actual
  // sum-checking enforcement for partners/team still depends on the
  // group/roster membership feature, not yet built -- this is a label
  // change only.)
  $threshold_label = t('Rating threshold');
  $threshold_description = t('Maximum eligible rating, in the chosen authority\'s own scale, to register.');
  if ($player_type_bundle === 'team') {
    $threshold_label = t('Team rating cap');
    $threshold_description = t('Maximum COMBINED rating, in the chosen authority\'s own scale, for the whole team to register.');
  }
  elseif ($player_type_bundle === 'partners') {
    $threshold_label = t('Partners rating cap');
    $threshold_description = t('Maximum COMBINED rating, in the chosen authority\'s own scale, for both partners to register.');
  }

  // Rating cap / Handicapped checkboxes -- see the comment above
  // $default_authority_id. Each independently reveals its own subordinate
  // fields in rating_fields_wrapper below; both share one Rating Authority
  // selection (confirmed: one authority per tournament, never two).
  $eligibility_default = array_filter(array(
    'rating_cap'  => ($default_threshold !== NULL && $default_threshold !== '') ? 'rating_cap' : 0,
    'handicapped' => ($default_points_per_game !== NULL && $default_points_per_game !== '') ? 'handicapped' : 0,
  ));
  $selected_eligibility = _pool_tournament_resolve_checkboxes($form_state, 'eligibility_modifiers', $eligibility_default);
  $needs_threshold = !empty($selected_eligibility['rating_cap']);
  $needs_handicap  = !empty($selected_eligibility['handicapped']);
  $needs_authority = $needs_threshold || $needs_handicap;

  $form['eligibility_modifiers_wrapper'] = array(
    '#type'       => 'container',
    '#tree'       => FALSE,
    '#attributes' => array('id' => 'eligibility-modifiers-wrapper'),
    '#weight'     => $game_type_weight + 1,
  );
  $form['eligibility_modifiers_wrapper']['eligibility_modifiers'] = array(
    '#type'          => 'checkboxes',
    '#title'         => t('Eligibility'),
    '#options'       => array('rating_cap' => t('Rating cap'), 'handicapped' => t('Handicapped')),
    '#default_value' => $eligibility_default,
    '#disabled'      => $registration_locked,
    '#ajax'          => array(
      'callback' => 'pool_tournament_tournament_eligibility_ajax_callback',
      'wrapper'  => 'rating-fields-wrapper',
    ),
  );

  $form['rating_fields_wrapper'] = array(
    '#type'       => 'container',
    '#tree'       => FALSE,
    '#attributes' => array('id' => 'rating-fields-wrapper'),
    '#weight'     => $game_type_weight + 1.5,
  );
  $form['rating_fields_wrapper']['rating_authority_id'] = array(
    '#type'          => 'select',
    '#title'         => t('Rating Authority'),
    '#options'       => array('' => t('- Select -')) + _pool_tournament_taxonomy_term_options('rating_authority'),
    '#default_value' => ($default_authority_id !== FALSE && $default_authority_id !== NULL) ? $default_authority_id : '',
    '#access'        => $needs_authority,
  );
  $form['rating_fields_wrapper']['rating_threshold'] = array(
    '#type'          => 'number',
    '#title'         => $threshold_label,
    '#description'   => $threshold_description,
    '#default_value' => ($default_threshold !== FALSE && $default_threshold !== NULL) ? $default_threshold : '',
    '#min'           => 0,
    '#access'        => $needs_threshold,
  );
  // Handicap parameters -- the orthogonal "Handicapped" checkbox, sharing
  // this wrapper/AJAX trigger with the "Rating cap" checkbox above purely
  // because both can independently reveal fields here, not because
  // they're mutually exclusive.
  $form['rating_fields_wrapper']['handicap_points_per_game'] = array(
    '#type'          => 'number',
    '#title'         => t('Handicap: points per game'),
    '#description'   => t('Fargo-point rating difference between opponents equal to one game of handicap (commonly 50 or 60).'),
    '#default_value' => ($default_points_per_game !== FALSE && $default_points_per_game !== NULL) ? $default_points_per_game : '',
    '#min'           => 1,
    '#access'        => $needs_handicap,
  );
  $form['rating_fields_wrapper']['handicap_max_game_diff'] = array(
    '#type'          => 'number',
    '#title'         => t('Handicap: max game differential'),
    '#description'   => t('Maximum number of games of handicap the rating difference can ever grant (commonly 2).'),
    '#default_value' => ($default_max_game_diff !== FALSE && $default_max_game_diff !== NULL) ? $default_max_game_diff : '',
    '#min'           => 0,
    '#access'        => $needs_handicap,
  );
  $form['#validate'][] = 'pool_tournament_tournament_rating_validate';

  // Tournament Director: also lives in pool_tournament_tournament_extra,
  // not a Field API field -- a Backdrop user account (uid), not
  // necessarily a player entity. Unlike team_size/rating_authority_id, not
  // conditional on any other field's value, but IS validated against the
  // roster: per the site owner's explicit decision (2026-10-29), a TD may
  // be a player elsewhere, just never on the tournament they're
  // directing -- hard block, see pool_tournament_tournament_td_uid_validate().
  $default_td_uid = NULL;
  if (!empty($form['#node']->nid)) {
    $default_td_uid = db_select('pool_tournament_tournament_extra', 'e')
      ->fields('e', array('td_uid'))
      ->condition('nid', $form['#node']->nid)
      ->execute()
      ->fetchField();
  }
  $form['td_uid'] = array(
    '#type'          => 'select',
    '#title'         => t('Tournament Director'),
    '#description'   => t('Records match results and manages play for this tournament. Does not need to be a registered player.'),
    '#options'       => array('' => t('- None -')) + _pool_tournament_user_options(),
    '#default_value' => ($default_td_uid !== FALSE && $default_td_uid !== NULL) ? $default_td_uid : '',
    '#weight'        => isset($form['field_venue_id']['#weight']) ? $form['field_venue_id']['#weight'] + 1 : 0,
  );
  $form['#validate'][] = 'pool_tournament_tournament_td_uid_validate';
}

/**
 * Blocks assigning a Tournament Director who is already a registered
 * player for this same tournament -- hard block, see
 * pool_tournament_registration_self_access()/roster_add_form_validate()
 * for the reverse direction (blocking the TD from being added as a
 * player). Only meaningful once the tournament already exists (a
 * brand-new tournament has no roster yet to conflict with).
 */
function pool_tournament_tournament_td_uid_validate($form, &$form_state) {
  if (empty($form_state['values']['td_uid']) || empty($form['#node']->nid)) {
    return;
  }
  $player = pool_tournament_player_for_user($form_state['values']['td_uid']);
  if (!$player) {
    return;
  }
  module_load_include('inc', 'pool_tournament', 'includes/pool_tournament.registration');
  if (pool_tournament_registration_load($form['#node']->nid, $player->id())) {
    form_set_error('td_uid', t('%label is already registered as a player for this tournament and cannot also be assigned as Tournament Director.', array('%label' => $player->label)));
  }
}

/**
 * Validate handler for the tournament node form's team_size field.
 *
 * Requires a value within the selected player_type's min_players/
 * max_players when they differ (today, only bundle 'team'); clears any
 * submitted value otherwise so a stale number left over from a previous
 * edit doesn't get persisted for a fixed-size player type.
 */
function pool_tournament_tournament_team_size_validate($form, &$form_state) {
  $player_type_id = isset($form_state['values']['field_player_type_id'][LANGUAGE_NONE][0]['value'])
    ? $form_state['values']['field_player_type_id'][LANGUAGE_NONE][0]['value']
    : NULL;

  $player_type = !empty($player_type_id) ? entity_load('player_type', $player_type_id) : FALSE;
  $is_variable_size = $player_type && $player_type->min_players != $player_type->max_players;

  if ($is_variable_size) {
    $size = isset($form_state['values']['team_size']) && $form_state['values']['team_size'] !== ''
      ? (int) $form_state['values']['team_size'] : NULL;
    if ($size === NULL || $size < $player_type->min_players || $size > $player_type->max_players) {
      form_set_error('team_size', t('Team size must be between @min and @max for %label.', array(
        '@min' => $player_type->min_players,
        '@max' => $player_type->max_players,
        '%label' => $player_type->label(),
      )));
    }
  }
  else {
    $form_state['values']['team_size'] = NULL;
  }
}

/**
 * Validate handler for the tournament node form's Mixed/Scotch format
 * checkboxes. Mixed only applies to bundle 'partners'; Scotch to
 * 'partners' or 'team'. Clears whichever doesn't apply so a stale value
 * left over from a previous edit (or from switching player_type) doesn't
 * get persisted.
 *
 * Does NOT validate that a Mixed pairing is actually one of each gender --
 * that depends on knowing which two players are paired together for a
 * given registration, a data model (partner/team roster grouping) that
 * doesn't exist yet. See [[pool-tournament-notification-system]] memory.
 */
function pool_tournament_tournament_format_modifiers_validate($form, &$form_state) {
  $player_type_id = isset($form_state['values']['field_player_type_id'][LANGUAGE_NONE][0]['value'])
    ? $form_state['values']['field_player_type_id'][LANGUAGE_NONE][0]['value']
    : NULL;
  $player_type = !empty($player_type_id) ? entity_load('player_type', $player_type_id) : FALSE;
  $bundle = $player_type ? $player_type->bundle() : NULL;

  $selected = isset($form_state['values']['format_modifiers']) ? array_filter($form_state['values']['format_modifiers']) : array();
  $form_state['values']['mixed']  = ($bundle === 'partners' && !empty($selected['mixed'])) ? 1 : NULL;
  $form_state['values']['scotch'] = (in_array($bundle, array('partners', 'team')) && !empty($selected['scotch'])) ? 1 : NULL;
}

/**
 * Resolves the effective selected ID for a tournament-node entity-
 * reference select (tournament_type, player_type, etc.) during form
 * build/rebuild -- the submitted value if this is an AJAX rebuild (the
 * user just changed the select but hasn't fully submitted the form yet),
 * falling back to the field's own #default_value on initial page load.
 */
function _pool_tournament_resolve_selected_id($form, $form_state, $field_name) {
  if (isset($form_state['values'][$field_name][LANGUAGE_NONE][0]['value'])) {
    return $form_state['values'][$field_name][LANGUAGE_NONE][0]['value'];
  }
  return isset($form[$field_name][LANGUAGE_NONE][0]['value']['#default_value'])
    ? $form[$field_name][LANGUAGE_NONE][0]['value']['#default_value']
    : NULL;
}

/**
 * Resolves the effective checked state of a #type 'checkboxes' group
 * (eligibility_modifiers, format_modifiers) during form build/rebuild --
 * the submitted array if this is an AJAX rebuild, falling back to the
 * group's own computed default otherwise. Mirrors
 * _pool_tournament_resolve_selected_id()'s role for single-value selects.
 *
 * @return array  Keyed by option key => the key itself if checked (never
 *   present, or 0, if unchecked) -- the same shape Form API's own
 *   'checkboxes' element uses for both #default_value and its submitted
 *   value, so callers can treat the return value identically either way.
 */
function _pool_tournament_resolve_checkboxes($form_state, $element_name, $default) {
  return isset($form_state['values'][$element_name]) ? $form_state['values'][$element_name] : $default;
}

/**
 * Resolves the effective selected game_type term id (base or variant)
 * during form build/rebuild -- the submitted game_type_base/game_type_
 * variant values if this is an AJAX rebuild, falling back to the node's
 * currently stored field_game_type_id on initial page load. Mirrors
 * _pool_tournament_resolve_selected_id()'s role for the plain-select
 * entity reference fields.
 */
function _pool_tournament_resolve_game_type_tid($form, $form_state) {
  if (isset($form_state['values']['game_type_variant']) && $form_state['values']['game_type_variant'] !== '') {
    return $form_state['values']['game_type_variant'];
  }
  if (isset($form_state['values']['game_type_base']) && $form_state['values']['game_type_base'] !== '') {
    return $form_state['values']['game_type_base'];
  }
  $node = $form['#node'];
  return isset($node->field_game_type_id[LANGUAGE_NONE][0]['tid'])
    ? $node->field_game_type_id[LANGUAGE_NONE][0]['tid']
    : NULL;
}

/**
 * Options for the Game Type radios -- the 'game_type' vocabulary's
 * top-level terms (the base games; see
 * _pool_tournament_create_game_type_vocabulary() in pool_tournament.install).
 */
function _pool_tournament_game_type_base_options() {
  $options = array();
  foreach (taxonomy_get_tree('game_type', 0, 1) as $term) {
    if ($term->depth === 0) {
      $options[$term->tid] = check_plain($term->name);
    }
  }
  return $options;
}

/**
 * Options for the Variant radios -- direct children of the given base
 * game term, or an empty array for a base game with no exclusive
 * variants (e.g. 9-Ball, One Pocket).
 */
function _pool_tournament_game_type_variant_options($base_tid) {
  $options = array();
  foreach (taxonomy_term_load_children($base_tid, 'game_type') as $term) {
    $options[$term->tid] = check_plain($term->name);
  }
  return $options;
}

/**
 * Flat tid => label options for the player preferences form's game_types
 * checkboxes -- every term in the vocabulary (both base games and
 * variants), variants indented so the hierarchy is still visible even
 * though the list itself is flat.
 */
function _pool_tournament_game_type_preference_options() {
  $options = array();
  foreach (taxonomy_get_tree('game_type', 0, 1) as $term) {
    $prefix = $term->depth > 0 ? '-- ' : '';
    $options[$term->tid] = $prefix . check_plain($term->name);
  }
  return $options;
}

/**
 * #ajax callback for the Game Type base radios -- rebuilds the variant
 * wrapper (a new base game means a new, usually empty, set of variants).
 */
function pool_tournament_tournament_game_type_base_ajax_callback($form, &$form_state) {
  return $form['game_type_variant_wrapper'];
}

/**
 * Validate handler that resolves the Game Type base/variant radios down
 * to the single tid field_game_type_id actually stores -- the variant's
 * tid if one was picked, otherwise the base game's own tid. Writes
 * directly into $form_state['values']['field_game_type_id'][LANGUAGE_NONE]
 * (a bare tid, matching what an 'options_select' widget's own element
 * would submit for a single-cardinality field -- see the comment above
 * where field_game_type_id's real widget is hidden in
 * pool_tournament_tournament_node_form_alter()); field_attach_submit()
 * only ever reads $form_state['values'], so this is safe even though the
 * real element itself never rendered.
 */
function pool_tournament_tournament_game_type_validate($form, &$form_state) {
  $base_tid    = !empty($form_state['values']['game_type_base']) ? $form_state['values']['game_type_base'] : NULL;
  $variant_tid = !empty($form_state['values']['game_type_variant']) ? $form_state['values']['game_type_variant'] : NULL;

  if (empty($base_tid)) {
    form_set_error('game_type_base', t('Game Type is required.'));
    return;
  }
  $form_state['values']['field_game_type_id'][LANGUAGE_NONE] = $variant_tid ?: $base_tid;
}

/**
 * #ajax callback for field_player_type_id -- replaces the team-size,
 * format-modifiers, and rating-fields wrappers (not just the one named in
 * field_player_type_id's own #ajax['wrapper']). Needed because Mixed/
 * Scotch availability and the rating threshold field's label (scalar vs.
 * combined cap) also depend on player_type, so a Player Type change has
 * to refresh all three. A plain render-array return only auto-replaces
 * the triggering element's own #ajax['wrapper']; replacing additional,
 * unrelated wrappers requires returning explicit commands instead.
 */
function pool_tournament_tournament_player_type_ajax_callback($form, &$form_state) {
  return array(
    '#type' => 'ajax',
    '#commands' => array(
      ajax_command_replace('#team-size-wrapper', backdrop_render($form['team_size_wrapper'])),
      ajax_command_replace('#format-modifiers-wrapper', backdrop_render($form['format_modifiers_wrapper'])),
      ajax_command_replace('#rating-fields-wrapper', backdrop_render($form['rating_fields_wrapper'])),
    ),
  );
}

/**
 * #ajax callback for the eligibility_modifiers (Rating cap/Handicapped)
 * checkboxes -- returns the rebuilt rating-fields wrapper.
 */
function pool_tournament_tournament_eligibility_ajax_callback($form, &$form_state) {
  return $form['rating_fields_wrapper'];
}

/**
 * Validate handler for the tournament node form's rating_authority_id/
 * rating_threshold/handicap_points_per_game/handicap_max_game_diff
 * fields, driven by the eligibility_modifiers checkboxes (Rating cap,
 * Handicapped) rather than a tournament_type bundle -- the entity those
 * checkboxes replaced (see the file header comment in
 * pool_tournament.module). The two checkboxes are independent: either,
 * both, or neither may be set. Clears whichever fields don't apply so a
 * stale value left over from a previous edit doesn't get persisted.
 */
function pool_tournament_tournament_rating_validate($form, &$form_state) {
  $selected = isset($form_state['values']['eligibility_modifiers']) ? array_filter($form_state['values']['eligibility_modifiers']) : array();
  $needs_threshold = !empty($selected['rating_cap']);
  $needs_handicap  = !empty($selected['handicapped']);
  $needs_authority = $needs_threshold || $needs_handicap;

  if ($needs_authority) {
    if (empty($form_state['values']['rating_authority_id'])) {
      form_set_error('rating_authority_id', t('A rating authority is required for a Rating cap or Handicapped tournament.'));
    }
  }
  else {
    $form_state['values']['rating_authority_id'] = NULL;
  }

  if ($needs_threshold) {
    $threshold = isset($form_state['values']['rating_threshold']) && $form_state['values']['rating_threshold'] !== ''
      ? (int) $form_state['values']['rating_threshold'] : NULL;
    if ($threshold === NULL || $threshold <= 0) {
      form_set_error('rating_threshold', t('A rating threshold is required when Rating cap is checked.'));
    }
  }
  else {
    $form_state['values']['rating_threshold'] = NULL;
  }

  if ($needs_handicap) {
    $points = isset($form_state['values']['handicap_points_per_game']) && $form_state['values']['handicap_points_per_game'] !== ''
      ? (int) $form_state['values']['handicap_points_per_game'] : NULL;
    if ($points === NULL || $points <= 0) {
      form_set_error('handicap_points_per_game', t('Points per game is required when Handicapped is checked.'));
    }
    $max_diff = isset($form_state['values']['handicap_max_game_diff']) && $form_state['values']['handicap_max_game_diff'] !== ''
      ? (int) $form_state['values']['handicap_max_game_diff'] : NULL;
    if ($max_diff === NULL || $max_diff < 0) {
      form_set_error('handicap_max_game_diff', t('Max game differential is required when Handicapped is checked.'));
    }
  }
  else {
    $form_state['values']['handicap_points_per_game'] = NULL;
    $form_state['values']['handicap_max_game_diff'] = NULL;
  }
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/**
 * Normalizes a venue phone number to (XXX) XXX-XXXX on save.
 *
 * Only reformats a plain 10-digit US number, or an 11-digit number with a
 * leading 1 (stripped first). Anything else -- an extension, an
 * international number, too few/many digits -- is left exactly as typed
 * rather than guessed at, since this field isn't required and venues may
 * reasonably enter it in a form this function doesn't recognize.
 */
function _pool_tournament_normalize_phone($phone) {
  $digits = preg_replace('/\D+/', '', $phone);
  if (strlen($digits) === 11 && $digits[0] === '1') {
    $digits = substr($digits, 1);
  }
  if (strlen($digits) === 10) {
    return sprintf('(%s) %s-%s', substr($digits, 0, 3), substr($digits, 3, 3), substr($digits, 6, 4));
  }
  return $phone;
}


/**
 * Returns an options array (id => label) for a given entity type.
 */
function _pool_tournament_entity_options($entity_type) {
  $entities = entity_load_multiple($entity_type);
  $options  = array();
  foreach ($entities as $entity) {
    $options[$entity->id()] = check_plain($entity->label());
  }
  return $options;
}

/**
 * Returns an options array (nid => title) of published venue nodes --
 * venue's replacement for _pool_tournament_entity_options('venue') now
 * that it's a content type, not a custom entity.
 */
function _pool_tournament_venue_preference_options() {
  $nids = db_select('node', 'n')
    ->fields('n', array('nid'))
    ->condition('type', 'venue')
    ->condition('status', 1)
    ->orderBy('title')
    ->execute()
    ->fetchCol();
  $options = array();
  foreach (node_load_multiple($nids) as $node) {
    $options[$node->nid] = check_plain($node->title);
  }
  return $options;
}

/**
 * Returns an options array (tid => name) for a flat (no-hierarchy)
 * vocabulary -- sanctioning_body/rating_authority's replacement for
 * _pool_tournament_entity_options() now that they're taxonomy vocabularies,
 * not custom entities. Unlike game_type, neither has variants/hierarchy to
 * walk, so a plain taxonomy_get_tree() list is all that's needed.
 */
function _pool_tournament_taxonomy_term_options($vocabulary) {
  $options = array();
  foreach (taxonomy_get_tree($vocabulary) as $term) {
    $options[$term->tid] = check_plain($term->name);
  }
  return $options;
}

/**
 * Returns an options array (uid => username) of active Backdrop user
 * accounts, for the Tournament Director select -- any active user is
 * eligible, not just ones with a player entity.
 */
function _pool_tournament_user_options() {
  $accounts = db_select('users', 'u')
    ->fields('u', array('uid', 'name'))
    ->condition('uid', 0, '>')
    ->condition('status', 1)
    ->orderBy('name')
    ->execute()
    ->fetchAllAssoc('uid');
  $options = array();
  foreach ($accounts as $uid => $account) {
    $options[$uid] = check_plain($account->name);
  }
  return $options;
}

/**
 * Returns a player's Backdrop preferences from the preference table.
 *
 * @return array  Keyed by preference_type => array of entity_ids.
 */
function _pool_tournament_player_preferences_load($player_id) {
  $result = db_select('pool_tournament_player_preference', 'p')
    ->fields('p', array('preference_type', 'entity_id'))
    ->condition('p.player_id', $player_id)
    ->execute();

  $prefs = array();
  foreach ($result as $row) {
    $prefs[$row->preference_type][] = $row->entity_id;
  }
  return $prefs;
}

/**
 * Resolves a Backdrop uid to a username string.
 */
function _pool_tournament_uid_to_name($uid) {
  $account = user_load($uid);
  return $account ? $account->name : '';
}
