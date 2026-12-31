class Animal {
    id : Int <- 1;
    reset() : SELF_TYPE { self };
    speak() : Int { id };
};

class Dog inherits Animal {
    speak() : Int { id + 10 };
};

class Cat inherits Animal {
    speak() : Int { id + 20 };
};

class Main inherits IO {
    main() : Object {
        let d : Dog <- (new Dog).reset(),
            c : Cat <- new Cat,
            pet : Animal <- if d = c then d else c fi,
            base_val : Int <- d@Animal.speak(),
            arr : Int[] <- new Int[5]
        in {
            if isvoid pet then out_int(0) else out_int(base_val + arr.length()) fi;
            case pet of
                x : Dog => out_int(x.speak());
                y : Cat => out_int(y.speak());
                z : Object => out_string("other\n");
            esac;
        }
    };
};
