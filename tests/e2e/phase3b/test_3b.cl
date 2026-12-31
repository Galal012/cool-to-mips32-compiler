class Buffer {
    data : Int[] <- new Int[4];
    count : Int <- 0;

    push(v : Int) : SELF_TYPE {
        {
            data[count] <- v;
            count <- count + 1;
            self;
        }
    };

    sum() : Int {
        let i : Int <- 0, acc : Int <- 0 in {
            while i < count loop {
                acc <- acc + data[i];
                i <- i + 1;
            } pool;
            acc;
        }
    };

    label() : Int { 100 };
};

class ScaledBuffer inherits Buffer {
    scale : Int <- 2;
    initial_bonus : Int <- scale * 5;

    label() : Int { 200 + scale };

    scaled_sum() : Int {
        sum() * scale + initial_bonus
    };

    clone_fresh() : SELF_TYPE {
        new SELF_TYPE
    };
};

class Main inherits IO {
    offset : Int <- 7;

    describe(b : Buffer) : Int {
        b.label()
    };

    bump(n : Int) : Int {
        {
            n <- n + offset;
            n;
        }
    };

    main() : Object {
        let x : Int <- in_int(),
            b1 : Buffer <- new Buffer,
            sb : ScaledBuffer <- new ScaledBuffer
        in {
            -- SELF_TYPE method chaining + Int[] attribute inside helper object
            sb.push(x).push(x + 5).push(3);

            out_string("sum=").out_int(sb.sum())
               .out_string(" scaled=").out_int(sb.scaled_sum())
               .out_string("\n");

            -- Dynamic dispatch via parent-typed formal + static dispatch @Buffer.label()
            out_string("dyn_base=").out_int(describe(b1))
               .out_string(" dyn_sub=").out_int(describe(sb))
               .out_string(" static=").out_int(sb@Buffer.label())
               .out_string("\n");

            -- new SELF_TYPE via @__cool_new_by_tag + formal parameter reassignment + Main attr
            let fresh : Buffer <- sb.clone_fresh() in
                out_string("clone_tag=").out_int(describe(fresh))
                   .out_string(" bump=").out_int(bump(5))
                   .out_string("\n");
        }
    };
};
