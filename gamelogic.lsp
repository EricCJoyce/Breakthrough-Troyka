;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Active game state

(defparameter *client-state* (make-gamestate))

;  Restore the starting position.
(defun initialize-client ()
  (replace (gamestate-bytes *client-state*)
           (initial-state-bytes))
  t
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  State import and export

;  Verify the representation of an incoming game state.
;  This does not establish whether the position is legally reachable.
(defun valid-state-bytes-p (bytes)
  (and (typep bytes 'gamestate-bytes)
       (loop for i from 0 below _none
             always (<= _empty (aref bytes i) _black))
       (<= (count _white bytes :end _none) 16)
       (<= (count _black bytes :end _none) 16)
       (or (= (aref bytes _off_to_move) _white_to_move)
           (= (aref bytes _off_to_move) _black_to_move))
  )
)

;  Import an independent copy of the given state's bytes.
;  Return NIL if the supplied representation is invalid.
(defun load-state-client (bytes)
  (when (valid-state-bytes-p bytes)
    (replace (gamestate-bytes *client-state*) bytes)
    t
  )
)

;  Return an independent copy of the active state's bytes.
(defun save-state-client ()
  (copy-seq (gamestate-bytes *client-state*))
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Turn

(defun now-to-move-client ()
  (now-to-move *client-state*)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Piece identities

(defun is-empty-client (index) (declare (type integer index))
  (is-empty *client-state* index)
)

(defun is-white-client (index) (declare (type integer index))
  (is-white *client-state* index)
)

(defun is-black-client (index) (declare (type integer index))
  (is-black *client-state* index)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Move generation

;  Pack a list of MOVE structures into an unsigned-byte vector.
(defun pack-moves (moves)
  (let ((bytes (make-array (* _move_byte_size (length moves)) :element-type '(unsigned-byte 8))))
    (loop for mv in moves
          for i from 0 by _move_byte_size
          do (setf (aref bytes i) (move-from mv))
             (setf (aref bytes (1+ i)) (move-to mv))
    )
    bytes
  )
)

;  Return all legal moves available to the side to move.
(defun get-moves-client ()
  (pack-moves
    (unless (is-terminal *client-state*)
            (get-moves *client-state*)
    )
  )
)

;  Return all legal moves available to the selected pawn.
(defun get-moves-index-client (index)
  (pack-moves
    (when (and (integerp index)
               (valid-index-p index)
               (not (is-terminal *client-state*))
               (if (= (now-to-move-client) _white_to_move)
                   (is-white-client index)
                   (is-black-client index)
               )
          )
          (get-moves-index *client-state* index)
    )
  )
)

;  Return an unsigned-byte vector containing all legal moves.
;  Each move occupies two consecutive elements: FROM and TO.
;  Return an empty vector if the game is over.
(defun get-moves-client ()
  (let* ((moves (unless (is-terminal *client-state*) (get-moves *client-state*)))
         (bytes (make-array (* _move_byte_size (length moves)) :element-type '(unsigned-byte 8)))
        )
        (loop for mv in moves
              for i from 0 by _move_byte_size
              do (setf (aref bytes i) (move-from mv))
                 (setf (aref bytes (1+ i)) (move-to mv))
        )
        bytes
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Move making

;  Apply a previously generated legal move.
;  The caller is responsible for legality and terminality.
(defun make-move-client (from to) (declare (type integer from to))
  (make-move *client-state* (new-move :from from :to to))
  t
)

;  Validate and apply a proposed move.
;  Return T on success, NIL on failure.
(defun try-move-client (from to)
  (when (and (integerp from)
             (integerp to)
             (valid-index-p from)
             (valid-index-p to)
             (not (is-terminal *client-state*))
             (if (= (now-to-move-client) _white_to_move)
                 (is-white-client from)
                 (is-black-client from))
             (some (lambda (mv)
                     (= (move-to mv) to))
                   (get-moves-index *client-state* from))
        )
        (make-move-client from to)
  )
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Win testing

(defun is-win-client ()
  (is-win *client-state*)
)

(defun is-terminal-client ()
  (is-terminal *client-state*)
)

;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;;
;  Display

(defun draw-client ()
  (draw *client-state*)
)