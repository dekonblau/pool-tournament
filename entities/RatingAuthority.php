<?php
/**
 * @file
 * RatingAuthority entity class.
 *
 * A rating/handicapping system (e.g. Fargo Rate, APA Equalizer) --
 * deliberately separate from sanctioning_body. The two are strongly
 * associated in practice (BCA/Fargo, APA/Equalizer) but not necessarily
 * linked -- BCA tournaments have used different rating systems in the
 * past. Bundle drives behavior (e.g. only 'fargo' has a live API lookup
 * wired up today), same pattern as tournament_type's bundle-driven logic.
 */

class RatingAuthority extends Entity {
  public $rating_authority_id;
  public $bundle;
  public $label;
  public $description;
  public $created;

  public function __construct(array $values = array(), $entity_type = 'rating_authority') {
    parent::__construct($values, $entity_type);
    if (empty($this->created)) {
      $this->created = REQUEST_TIME;
    }
  }

  public function entityType() { return 'rating_authority'; }
  public function label() { return $this->label; }
  public function id() { return isset($this->rating_authority_id) ? $this->rating_authority_id : NULL; }
  public function bundle() { return $this->bundle; }
  public function uri() {
    return array('path' => 'rating-authority/' . $this->id(), 'options' => array());
  }
}
