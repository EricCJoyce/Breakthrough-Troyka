(defconstant _none 64)
(defconstant _empty 0)
(defconstant _white 1)
(defconstant _black 2)
(defconstant _white_to_move 0)
(defconstant _black_to_move 1)
(defconstant _game_ongoing 0)
(defconstant _game_over_white_wins 1)
(defconstant _game_over_black_wins 2)
                                                                    ;  Draws are impossible in Troyka's Breakthrough.
(defconstant _gamestate_byte_size 33)                               ;  Number of bytes needed to store a GameState structure.
(defconstant _move_byte_size 2)                                     ;  Number of bytes needed to store a Move structure.
(defconstant _max_num_targets 48)                                   ;  A (tight) upper bound on how many distinct destinations (not distinct moves)
                                                                    ;  may be available to a player from a single index.
(defconstant _max_moves 64)                                         ;  A (generous) upper bound on how many moves are available to a team in a single turn.

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Typedefs

(defclass gamestate ()                                              ;  Class does not extend anything.
  (                                                                 ;  Class slots.
   (board :accessor gamestate-board                                 ;  64 integers.
          :initarg :board
          :initform (vector _white _white _white _white _white _white _white _white
                            _white _white _white _white _white _white _white _white
                            _empty _empty _empty _empty _empty _empty _empty _empty
                            _empty _empty _empty _empty _empty _empty _empty _empty
                            _empty _empty _empty _empty _empty _empty _empty _empty
                            _empty _empty _empty _empty _empty _empty _empty _empty
                            _black _black _black _black _black _black _black _black 
                            _black _black _black _black _black _black _black _black))
   (to-move :accessor gamestate-to-move                             ;  The side now to move, in {_white_to_move, _black_to_move}.
            :initarg :to-move
            :initform _white_to_move)
  )
)

(defclass move ()                                                   ;  Class does not extend anything.
  (                                                                 ;  Class slots.
   (from :accessor move-from                                        ;  Index in [0, 64), or equal to _none if this move is uninitialized.
         :initarg :from
         :initform _none)
   (to :accessor move-to                                            ;  Index in [0, 64), or equal to _none if this move is uninitialized.
       :initarg :to
       :initform _none)
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Turn

;  Return a character indicating which team is now to move.
(defmethod now-to-move ((gs gamestate))
  (gamestate-to-move gs)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Piece identities

;  If index is in range and the vector element at that index is _empty.
(defmethod is-empty ((gs gamestate) index)
  (and (< index _none)
       (eq (svref (gamestate-board gs) index) _empty)
  )
)

;  If index is in range and the vector element at that index is _white.
(defmethod is-white ((gs gamestate) index)
  (and (< index _none)
       (eq (svref (gamestate-board gs) index) _white)
  )
)

;  If index is in range and the vector element at that index is _black.
(defmethod is-black ((gs gamestate) index)
  (and (< index _none)
       (eq (svref (gamestate-board gs) index) _black)
  )
)

;  Are pieces at i and at j on the same team?
;  Or are the pieces at i and j on allied teams?
(defmethod same-side ((gs gamestate) i j)
  (and (< i _none)
       (< j _none)
       (or (and (is-white gs i) (is-white gs j))
           (and (is-black gs i) (is-black gs j))
       )
  )
)

;  Are pieces at i and at j on different teams?
;  (Note that this is not the same as one index being empty.)
(defmethod opposed ((gs gamestate) i j)
  (and (< i _none)
       (< j _none)
       (or (and (is-white gs i) (is-black gs j))
           (and (is-black gs i) (is-white gs j))
       )
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Collect pieces

;  Return list of indices occupied by white pawns.
(defmethod get-white ((gs gamestate))
  (remove nil (mapcar #'(lambda (x) (if (is-white gs x) x)) (loop for x from 0 below _none by 1 collect x)))
)

;  Return list of indices occupied by black pawns.
(defmethod get-black ((gs gamestate))
  (remove nil (mapcar #'(lambda (x) (if (is-black gs x) x)) (loop for x from 0 below _none by 1 collect x)))
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Move making

(defmethod make-move ((gs gamestate) (mv move))
  (if (and (< (move-from mv) _none)                                 ;  Make sure move is in range.
           (< (move-to mv)   _none)                                 ;  This may only be a move or a capture.
           (or (and (is-white gs (move-from mv)) (is-black gs (move-to mv)))
               (and (is-white gs (move-from mv)) (is-empty gs (move-to mv)))
               (and (is-black gs (move-from mv)) (is-white gs (move-to mv)))
               (and (is-black gs (move-from mv)) (is-empty gs (move-to mv)))
           )
      )
      (progn (setf (svref (gamestate-board gs) (move-to mv)) (svref (gamestate-board gs) (move-from mv)))
             (setf (svref (gamestate-board gs) (move-from mv)) _empty)
      )
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Board logic

;  Compute the COLUMN in which given index is included.
(defmethod col (index)
  (if (and (< index _none) (>= index 0))
      (logand index 7)                                              ;  i & 7 == i % 8 because 8 is a power of 2.
      _none)
)

;  Compute the ROW in which given index is included.
(defmethod row (index)
  (if (and (< index _none) (>= index 0))
      (/ (- index (logand index 7)) 8)                              ;  i & 7 == i % 8 because 8 is a power of 2.
      _none)
)

;  Return the index UP from the given index.
(defmethod u (index)
  (if (< index _none)
      (if (eq (row (+ index 8)) (+ (row index) 1))
          (+ index 8)
          _none)
      _none)
)

;  Return the index DOWN from the given index.
(defmethod d (index)
  (if (< index _none)
      (if (eq (row (- index 8)) (- (row index) 1))
          (- index 8)
          _none)
      _none)
)

;  Return the index LEFT from the given index
(defmethod l (index)
  (if (< index _none)
      (if (eq (row (- index 1)) (row index))
          (- index 1)
           _none)
      _none)
)

;  Return the index RIGHT from the given index
(defmethod r (index)
  (if (< index _none)
      (if (eq (row (+ index 1)) (row index))
          (+ index 1)
          _none)
      _none)
)

;  Return the index UP-LEFT from the given index.
(defmethod ul (index)
  (if (< index _none)
      (if (eq (row (+ index 7)) (+ (row index) 1))
          (+ index 7)
          _none)
      _none)
)

;  Return the index UP-RIGHT from the given index.
(defmethod ur (index)
  (if (< index _none)
      (if (eq (row (+ index 9)) (+ (row index) 1))
          (+ index 9)
          _none)
      _none)
)

;  Return the index DOWN-RIGHT from the given index.
(defmethod dr (index)
  (if (< index _none)
      (if (eq (row (- index 7)) (- (row index) 1))
          (- index 7)
          _none)
      _none)
)

;  Return the index DOWN-LEFT from the given index.
(defmethod dl (index)
  (if (< index _none)
      (if (eq (row (- index 9)) (- (row index) 1))
          (- index 9)
          _none)
      _none)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Move generation

;  Return a list of <MOVE> objects for all moves available to the pawn at 'index'.
(defmethod get-pawn-moves ((gs gamestate) index)
  (let ((v nil))
       (cond ((is-white gs index) (progn
                                         (if (is-empty gs (u index))
                                             (if v (setf v (append v (list (make-instance 'move :from index :to (u index)))))
                                                   (setf v (list (make-instance 'move :from index :to (u index))))))
                                         (if (or (is-empty gs (ul index))
                                                 (is-black gs (ul index)))
                                             (if v (setf v (append v (list (make-instance 'move :from index :to (ul index)))))
                                                   (setf v (list (make-instance 'move :from index :to (ul index))))))
                                         (if (or (is-empty gs (ur index))
                                                 (is-black gs (ur index)))
                                             (if v (setf v (append v (list (make-instance 'move :from index :to (ur index)))))
                                                   (setf v (list (make-instance 'move :from index :to (ur index))))))
                                  ))
             ((is-black gs index) (progn
                                         (if (is-empty gs (d index))
                                             (if v (setf v (append v (list (make-instance 'move :from index :to (d index)))))
                                                   (setf v (list (make-instance 'move :from index :to (d index))))))
                                         (if (or (is-empty gs (dl index))
                                                 (is-white gs (dl index)))
                                             (if v (setf v (append v (list (make-instance 'move :from index :to (dl index)))))
                                                   (setf v (list (make-instance 'move :from index :to (dl index))))))
                                         (if (or (is-empty gs (dr index))
                                                 (is-white gs (dr index)))
                                             (if v (setf v (append v (list (make-instance 'move :from index :to (dr index)))))
                                                   (setf v (list (make-instance 'move :from index :to (dr index))))))
                                  ))
       )
       v)
)

;  Return a list of <MOVE> objects for the side to move.
(defmethod get-moves ((gs gamestate))
  (let ((v nil) (indices (cond ((eq (now-to-move gs) _white_to_move) (get-white gs)) 
                               ((eq (now-to-move gs) _black_to_move) (get-black gs)))))
       (do ((i 0 (+ i 1)))
           ((eq i (length indices)))
           (if v
               (setf v (append v (get-moves-index gs (nth i indices))))
               (setf v (get-moves-index gs (nth i indices)))) )
       v)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Win testing

;  Given a game state, return
;    _game_ongoing         if the state is not a win for either player,
;    _game_over_white_wins if the state is a win for white,
;    _game_over_black_wins if the state is a win for black.
(defmethod is-win ((gs gamestate))
  (let ((white-rows (mapcar #'row (get-white gs)))
        (black-rows (mapcar #'row (get-black gs)))
        (moves (get-moves gs)))
        (win (cond ((member 7 white-rows) _game_over_white_wins)
                   ((member 0 black-rows) _game_over_black_wins)
                   ((and (eq (length moves) 0) (eq (now-to-move gs) _black_to_move)) _game_over_white_wins)
                   ((and (eq (length moves) 0) (eq (now-to-move gs) _white_to_move)) _game_over_black_wins)
             ))
       win)
)

(defmethod is-terminal ((gs gamestate))
  (not (eq (is-win gs) _game_ongoing)))

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Display

;  Draw the board given a game state.
(defmethod draw ((gs gamestate))
  (do ((y 7 (- y 1)))
      ((< y 0))
      (progn (do ((x 0 (+ x 1)))
                 ((eq x 8))
                 (cond ((is-empty gs (+ x (* y 8))) (format t ". "))
                       ((is-white gs (+ x (* y 8))) (format t "W "))
                       ((is-black gs (+ x (* y 8))) (format t "B "))
                 )
             )
             (format t "~%")
      )
  )
)
