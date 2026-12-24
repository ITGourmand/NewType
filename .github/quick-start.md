```sh
NewType "1/7 + 1/14"          # 0.2(142857) = 3/14
NewType "sin(pi/6) == 1/2"    # true
```

```cpp
#include "NewType/NewType.hpp"
#include "NewType/NewMath.hpp"
using namespace NewType;

Math::sqrt(2) * Math::sqrt(2) == 2;    // true
Math::power(2, 200);                   // every digit
```

```python
from newtype import Number, sqrt

Number("1/3") * 3 == 1    # True
sqrt(8)                   # Number('2*sqrt(2)')
```

```js
import createModule from '@itgourmand/newtype';

const newtype = await createModule();
new newtype.Number('1/3').multiply(3).equals(1);    // true
newtype.sqrt(8).text();                             // '2*sqrt(2)'
```
