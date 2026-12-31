class Main inherits IO {
    main() : Object {
        let n : Int <- in_int(),
            arr : Int[] <- new Int[n],
            i : Int <- 0
        in {
            -- 1. Verify length() and zero-initialization
            out_int(arr.length());
            out_string(" ");
            out_int(arr[0]);
            out_string("\n");

            -- 2. Fill array using +, *, /, while
            while i < arr.length() loop {
                arr[i] <- (i + 1) * 10 / 3;
                i <- i + 1;
            } pool;

            -- 3. Print array elements
            i <- 0;
            while i < arr.length() loop {
                if 0 < i then out_string(" ") else self fi;
                out_int(arr[i]);
                i <- i + 1;
            } pool;
            out_string("\n");

            -- 4. Test let shadowing, default init, ~, not, <=, =, isvoid, if/else value
            let x : Int <- 5 in
                let x : Int <- x + 2, uninit : Int, empty_arr : Int[] in
                    let score : Int <-
                        if not (x <= 5) then
                            if ~x = 0 - 7 then 100 else 0 fi
                        else
                            0
                        fi,
                        void_flag : Int <- if isvoid empty_arr then 1 else 0 fi
                    in {
                        out_int(score + uninit + void_flag);
                        out_string("\n");
                    };

            -- 5. Mini 2x2 ASCII grid via out_string (tests Game of Life rendering path)
            i <- 0;
            while i < arr.length() loop {
                if not (arr[i] < 10) then
                    out_string("#")
                else
                    out_string(".")
                fi;
                if i = 1 then out_string("\n") else self fi;
                i <- i + 1;
            } pool;
            out_string("\n");
        }
    };
};
