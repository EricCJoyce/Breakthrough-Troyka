;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Noyes: perspective-normalized, channel-first binary feature planes.
;  Friendly is a side-to-move value (_white_to_move or _black_to_move), NOT an occupancy value (_white or _black).

(defconstant _feature_planes 8)
(defconstant _feature_plane_size 64)
(defconstant _feature_count (* _feature_planes _feature_plane_size))

(defconstant _plane_friendly 0)
(defconstant _plane_enemy 1)
(defconstant _plane_friendly_protected 2)
(defconstant _plane_enemy_protected 3)
(defconstant _plane_friendly_vulnerable 4)
(defconstant _plane_enemy_vulnerable 5)
(defconstant _plane_friendly_passed 6)
(defconstant _plane_enemy_passed 7)

;  Preserve columns; reverse rows when interpreting for Black.
;  Friendly pawns always advance toward increasing interpreted row numbers.
(defun feature-index (index friendly) (declare (type integer index friendly))
  (if (= friendly _white_to_move)
      index
      (logxor index 56)
  )
)

;  Is the occupied square defended by a pawn of its own color?
(defun pawn-protected-p (gs index) (declare (type gamestate gs) (type integer index))
  (cond ((is-white gs index)
         (or (is-white gs (dl index)) (is-white gs (dr index))))
        ((is-black gs index)
         (or (is-black gs (ul index)) (is-black gs (ur index))))
        (t nil)
  )
)

;  Can an enemy pawn capture this pawn geometrically on its next turn?
;  Protection does not negate vulnerability: the two planes are independent.
(defun pawn-vulnerable-p (gs index) (declare (type gamestate gs) (type integer index))
  (cond ((is-white gs index)
         (or (is-black gs (ul index)) (is-black gs (ur index))))
        ((is-black gs index)
         (or (is-white gs (dl index)) (is-white gs (dr index))))
        (t nil)
  )
)

;  A structural passed pawn: no enemy pawn strictly ahead on its own file
;  or either adjacent file. This does not guarantee an unobstructed path
;  or immunity from interception by a pawn on a more distant file.
(defun pawn-passed-p (gs index) (declare (type gamestate gs) (type integer index))
  (when (or (is-white gs index) (is-black gs index))
    (let* ((white (is-white gs index))
           (enemy (if white _black _white))
           (x (col index))
           (y (row index))
           (first-row (if white (1+ y) 0))
           (last-row (if white 7 (1- y))))
      (not (loop for yy from first-row to last-row
                 thereis (loop for xx from (max 0 (1- x)) to (min 7 (1+ x))
                               thereis (= (occupancy gs (+ xx (* 8 yy))) enemy)
                         )
           )
      )
    )
  )
)

;  Return a fresh vector of 512 single floats (0.0 or 1.0), channel first.
;  Feature offset = plane * 64 + interpreted row * 8 + column.
;  No state is changed. Terminal positions can also be interpreted, although
;  a searcher should use the exact game outcome instead of a neural estimate.
(defun interpret (gs &optional (friendly (now-to-move gs))) (declare (type gamestate gs))
  (unless (or (eql friendly _white_to_move) (eql friendly _black_to_move))
          (error "Invalid friendly side: ~S" friendly))
  (let ((features (make-array _feature_count :element-type 'single-float :initial-element 0.0f0))
        (friendly-occupancy (if (= friendly _white_to_move) _white _black)))
       (loop for index from 0 below _none
             for piece = (occupancy gs index)
             unless (= piece _empty) do
               (let* ((side (if (= piece friendly-occupancy) 0 1))
                      (i (feature-index index friendly)))
                     (setf (aref features (+ (* (+ _plane_friendly side) _feature_plane_size) i)) 1.0f0)
                     (when (pawn-protected-p gs index)
                       (setf (aref features (+ (* (+ _plane_friendly_protected side) _feature_plane_size) i)) 1.0f0))
                     (when (pawn-vulnerable-p gs index)
                       (setf (aref features (+ (* (+ _plane_friendly_vulnerable side) _feature_plane_size) i)) 1.0f0))
                     (when (pawn-passed-p gs index)
                       (setf (aref features (+ (* (+ _plane_friendly_passed side) _feature_plane_size) i)) 1.0f0))
               )
       )
       features
  )
)
