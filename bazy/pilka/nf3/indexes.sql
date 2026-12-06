SET search_path = nf3;

CREATE INDEX clubs_competition_idx    ON clubs (competition_id);
CREATE INDEX clubs_country_idx        ON clubs (country_id);
CREATE INDEX players_club_idx         ON players (club_id);
CREATE INDEX players_position_idx     ON players (position_id);
CREATE INDEX players_citizenship_idx  ON players (citizenship_id);
CREATE INDEX transfers_player_idx     ON transfers (player_id, transfer_date);
CREATE INDEX transfers_to_club_idx    ON transfers (to_club_id);
CREATE INDEX transfers_season_idx     ON transfers (season);
CREATE INDEX matches_competition_idx  ON matches (competition_id, season);
CREATE INDEX matches_date_idx         ON matches (match_date);
CREATE INDEX appearances_player_idx   ON appearances (player_id);
CREATE INDEX appearances_club_idx     ON appearances (club_id);
