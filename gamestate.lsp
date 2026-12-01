(defconstant _none 64)
(defconstant _empty 0)                                              ;  Occupancy value, signifying "unoccupied".
(defconstant _white 1)                                              ;  Occupied by a white pawn.
(defconstant _black 2)                                              ;  Occupied by a black pawn.
(defconstant _white_to_move 0)
(defconstant _black_to_move 1)
(defconstant _game_ongoing 0)
(defconstant _game_over_white_wins 1)
(defconstant _game_over_black_wins 2)
                                                                    ;  Draws are impossible in Troyka's Breakthrough.
(defconstant _gamestate_byte_size 65)                               ;  Internally, Lisp treats a gamestate like 65 bytes.
(defconstant _move_byte_size 2)                                     ;  A move is two bytes.
(defconstant _off_to_move 64)                                       ;  Byte offset of the side-to-move.

(defconstant _max_num_targets 3)                                    ;  A (tight) upper bound on how many distinct destinations (not distinct moves)
                                                                    ;  may be available to a player from a single index.
(defconstant _max_moves 48)                                         ;  A safe upper bound on how many moves are available to a team in a single turn.

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Typedefs

(deftype gamestate-bytes ()
  '(simple-array (unsigned-byte 8) (65))
)

(defun initial-state-bytes ()                                       ;  B B B B B B B B
  (let ((bytes (make-array _gamestate_byte_size                     ;  B B B B B B B B
                           :element-type '(unsigned-byte 8)         ;  . . . . . . . .
                           :initial-element _empty)))               ;  . . . . . . . .
    (fill bytes _white :start 0 :end 16)                            ;  . . . . . . . .
    (fill bytes _black :start 48 :end 64)                           ;  . . . . . . . .
    (setf (aref bytes _off_to_move) _white_to_move)                 ;  W W W W W W W W
    bytes)                                                          ;  W W W W W W W W
)

(defstruct (gamestate (:copier nil))
  (bytes (initial-state-bytes) :type gamestate-bytes)
)

(defstruct (move (:constructor new-move))
  (from _none :type (integer 0 64))
  (to   _none :type (integer 0 64))
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Cloning

(defun clone-gamestate (gs) (declare (type gamestate gs))
  (make-gamestate :bytes (copy-seq (gamestate-bytes gs)))
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Turn

;  Return an integer indicating which team is now to move.
(defun now-to-move (gs) (declare (type gamestate gs))
  (aref (gamestate-bytes gs) _off_to_move)
)

(defun switch-turn (gs) (declare (type gamestate gs))
  (setf (aref (gamestate-bytes gs) _off_to_move)
        (logxor (now-to-move gs) 1))
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Piece identities

(defun valid-index-p (index) (declare (type integer index))
  (and (<= 0 index)
       (< index _none)
  )
)

(defun occupancy (gs index) (declare (type gamestate gs) (type integer index))
  (aref (gamestate-bytes gs) index)
)

;  If index is in range and the vector element at that index is _empty.
(defun is-empty (gs index) (declare (type gamestate gs) (type integer index))
  (and (valid-index-p index)
       (= (occupancy gs index) _empty)
  )
)

;  If index is in range and the vector element at that index is _white.
(defun is-white (gs index) (declare (type gamestate gs) (type integer index))
  (and (valid-index-p index)
       (= (occupancy gs index) _white)
  )
)

;  If index is in range and the vector element at that index is _black.
(defun is-black (gs index) (declare (type gamestate gs) (type integer index))
  (and (valid-index-p index)
       (= (occupancy gs index) _black)
  )
)

;  Are pieces at i and at j on the same team?
;  Or are the pieces at i and j on allied teams?
(defun same-side (gs i j) (declare (type gamestate gs) (type integer i j))
  (or (and (is-white gs i) (is-white gs j))
      (and (is-black gs i) (is-black gs j))
  )
)

;  Are pieces at i and at j on different teams?
;  (Note that this is not the same as one index being empty.)
(defun opposed (gs i j) (declare (type gamestate gs) (type integer i j))
  (or (and (is-white gs i) (is-black gs j))
      (and (is-black gs i) (is-white gs j))
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Collect pieces

;  Return list of indices occupied by white pawns.
(defun get-white (gs) (declare (type gamestate gs))
  (loop for i from 0 below _none
        when (is-white gs i)
        collect i)
)

;  Return list of indices occupied by black pawns.
(defun get-black (gs) (declare (type gamestate gs))
  (loop for i from 0 below _none
        when (is-black gs i)
        collect i)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Move making

;  Apply a previously validated legal move to a nonterminal game state.
;  Mutate the given game state and return it.
;  No legality checks are performed.
(defun make-move (gs mv) (declare (type gamestate gs) (type move mv))
  (let ((from (move-from mv))
        (to   (move-to mv))
        (bytes (gamestate-bytes gs))
       )
       (setf (aref bytes to) (aref bytes from))
       (setf (aref bytes from) _empty)
       (switch-turn gs)
       gs
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Board logic

;  Compute the COLUMN in which given index is included.
(defun col (index) (declare (type integer index))
  (if (valid-index-p index)
      (logand index 7)                                              ;  i & 7 == i % 8 because 8 is a power of 2.
      _none)
)

;  Compute the ROW in which given index is included.
(defun row (index) (declare (type integer index))
  (if (valid-index-p index)
      (ash index -3)                                                ;  Binary shift right by 3 bits.
      _none)                                                        ;  (Floor division by 8).
)

;  Return the index UP from the given index.
(defun u (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (+ index 8)) (+ (row index) 1))
      )
      (+ index 8)
      _none)
)

;  Return the index DOWN from the given index.
(defun d (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (- index 8)) (- (row index) 1))
      )
      (- index 8)
      _none)
)

;  Return the index LEFT from the given index
(defun l (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (- index 1)) (row index))
      )
      (- index 1)
      _none)
)

;  Return the index RIGHT from the given index
(defun r (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (+ index 1)) (row index))
      )
      (+ index 1)
      _none)
)

;  Return the index UP-LEFT from the given index.
(defun ul (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (+ index 7)) (+ (row index) 1))
      )
      (+ index 7)
      _none)
)

;  Return the index UP-RIGHT from the given index.
(defun ur (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (+ index 9)) (+ (row index) 1))
      )
      (+ index 9)
      _none)
)

;  Return the index DOWN-RIGHT from the given index.
(defun dr (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (- index 7)) (- (row index) 1))
      )
      (- index 7)
      _none)
)

;  Return the index DOWN-LEFT from the given index.
(defun dl (index) (declare (type integer index))
  (if (and (valid-index-p index)
           (= (row (- index 9)) (- (row index) 1))
      )
      (- index 9)
      _none)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Move generation

;  Return a list of <MOVE> objects for all moves available to the pawn at 'index'.
(defun get-moves-index (gs index) (declare (type gamestate gs) (type integer index))
  (when (or (is-white gs index)
            (is-black gs index)
        )
        (let* ((white (is-white gs index))
               (straight (if white (u index) (d index)))
               (left     (if white (ul index) (dl index)))
               (right    (if white (ur index) (dr index)))
               (moves nil)
              )
              (when (is-empty gs straight)
                    (push (new-move :from index :to straight) moves)
              )
              (when (or (is-empty gs left)
                        (opposed gs index left)
                    )
                    (push (new-move :from index :to left) moves)
              )
              (when (or (is-empty gs right)
                        (opposed gs index right)
                    )
                    (push (new-move :from index :to right) moves)
              )
              (nreverse moves)
        )
  )
)

;  Return a list of <MOVE> objects for the side to move.
(defun get-moves (gs) (declare (type gamestate gs))
  (loop for index in
        (if (= (now-to-move gs) _white_to_move)
            (get-white gs)
            (get-black gs)
        )
        append (get-moves-index gs index)
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Win testing

;  Given a game state, return
;    _game_ongoing         if the state is not a win for either player,
;    _game_over_white_wins if the state is a win for white,
;    _game_over_black_wins if the state is a win for black.
(defun is-win (gs) (declare (type gamestate gs))
  (cond ((loop for i from 56 below 64 thereis (is-white gs i)) _game_over_white_wins)
        ((loop for i from 0 below 8 thereis (is-black gs i)) _game_over_black_wins)
        ((not (loop for i from 0 below _none thereis (is-black gs i))) _game_over_white_wins)
        ((not (loop for i from 0 below _none thereis (is-white gs i))) _game_over_black_wins)
        (t _game_ongoing)
  )
)

(defun is-terminal (gs) (declare (type gamestate gs))
  (/= (is-win gs) _game_ongoing)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Display

;  Draw the board given a game state.
(defun draw (gs) (declare (type gamestate gs))
  (loop for y from 7 downto 0 do
        (loop for x from 0 below 8
              for index = (+ x (* y 8)) do (format t "~A " (cond ((is-white gs index) "W")
                                                                 ((is-black gs index) "B")
                                                                 (t ".")
                                                           )
                                           )
        )
        (terpri)
  )
)
