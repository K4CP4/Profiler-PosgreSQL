SET search_path = nf1;

CREATE INDEX players_club_idx         ON players (club_id);
CREATE INDEX players_group_idx        ON players (position_group);
CREATE INDEX transfers_player_idx     ON transfers (player_id, transfer_date);
CREATE INDEX transfers_season_idx     ON transfers (season);
CREATE INDEX matches_competition_idx  ON matches (competition_id, season);
CREATE INDEX matches_home_club_idx    ON matches (home_club_id);
CREATE INDEX matches_date_idx         ON matches (match_date);
CREATE INDEX appearances_player_idx   ON appearances (player_id);
CREATE INDEX appearances_competition_idx ON appearances (competition_id, season);
