"""Strict bounded data used by MCP, dashboard and firmware. No output writes."""
from __future__ import annotations
import math
from typing import Annotated, Literal
from pydantic import BaseModel, ConfigDict, Field, model_validator

Finite = Annotated[float, Field(allow_inf_nan=False)]
class Strict(BaseModel):
    model_config = ConfigDict(extra='forbid', strict=True, serialize_by_alias=True)

class Profile(Strict):
    schema_version: Literal[1] = Field(default=1, alias="schema")
    revision: Annotated[int, Field(ge=1, le=4294967295)] = 1
    id: Annotated[str, Field(min_length=1, max_length=64)]
    name: Annotated[str, Field(min_length=1, max_length=64)]
    context: Annotated[str, Field(max_length=128)] = ''
    weight: Annotated[Finite, Field(ge=0, le=5000)] = 0
    trackAfter: Annotated[int, Field(ge=30, le=300)] = 90
    maxSeconds: Annotated[int, Field(ge=60, le=3600)] = 900
    heatLimit: Annotated[Finite, Field(ge=1, le=100)] = 70
    trim: Annotated[Finite, Field(ge=0, le=20)] = 10
    fanMinimum: Annotated[Finite, Field(ge=10, le=100)] = 30
    tempLimit: Annotated[Finite, Field(ge=80, le=240)] = 230
    points: Annotated[list[list[Finite]], Field(min_length=2, max_length=64)]

    @model_validator(mode='after')
    def check(self):
        if any(any(ord(c)<32 for c in v) for v in [self.id,self.name,self.context]):
            raise ValueError('Text cannot contain control characters')
        if self.fanMinimum!=int(self.fanMinimum):raise ValueError('Minimum fan must be an integer percent')
        last=-1
        for r in self.points:
            if len(r)!=4: raise ValueError('Each point is [seconds, BT C, heat %, fan %]')
            t,bt,h,f=r
            if t!=int(t) or t<=last or t>self.maxSeconds or not 1<=bt<=220 or bt>=self.tempLimit or not 0<=h<=self.heatLimit or not self.fanMinimum<=f<=100:
                raise ValueError('Points must have increasing integer times and obey all limits')
            last=t
        if self.points[0][0]!=0 or last<=self.trackAfter: raise ValueError('Begin at 0; endpoint must follow tracking start')
        return self

class CalibrationPlan(Strict):
    baselineSeconds: Annotated[int,Field(ge=30,le=120)]=45
    stepSeconds: Annotated[int,Field(ge=180,le=600)]=360
    maxSeconds: Annotated[int,Field(ge=600,le=1800)]=1500
    heat: Annotated[int,Field(ge=5,le=40)]=20
    fan: Annotated[int,Field(ge=10,le=100)]=30
    tempLimit: Annotated[Finite,Field(ge=100,le=220)]=180
    verifyTarget: Annotated[Finite,Field(ge=80,le=205)]=120
    band: Annotated[Finite,Field(ge=1,le=3)]=2
    dwellSeconds: Annotated[int,Field(ge=15,le=90)]=30
    kind: Literal[0,1,2]=1
    @model_validator(mode='after')
    def check(self):
        if self.maxSeconds<self.baselineSeconds+self.stepSeconds+300: raise ValueError('Leave at least 300 seconds beyond the response test')
        if self.verifyTarget>self.tempLimit-15: raise ValueError('Verification target must be at least 15 C below ceiling')
        return self

class Preset(Strict):
    schema_version: Literal[1] = Field(default=1, alias="schema")
    revision: Annotated[int,Field(ge=1,le=4294967295)]=1
    name: Annotated[str,Field(min_length=1,max_length=64)]
    scope: Literal['preheat','beans']='preheat'
    kind: Literal[0,1,2]=1
    kp: Annotated[Finite,Field(ge=0,le=100)]
    ki: Annotated[Finite,Field(ge=0,le=100)]
    kd: Annotated[Finite,Field(ge=0,le=100)]
    limit: Annotated[Finite,Field(ge=1,le=100)]=70
    slew: Annotated[Finite,Field(ge=1,le=100)]=5
    period: Annotated[int,Field(ge=500,le=2000)]=1000
    b0: Annotated[Finite,Field(ge=0,le=10)]=0
    wc: Annotated[Finite,Field(ge=.001,le=.1)]=.03
    wo: Annotated[Finite,Field(ge=.001,le=.5)]=.15
    fan: Annotated[int,Field(ge=10,le=100)]=30
    band: Annotated[Finite,Field(ge=.5,le=5)]=2
    dwell: Annotated[Finite,Field(ge=5,le=120)]=15
    timeout: Annotated[Finite,Field(ge=5,le=60)]=30
    @model_validator(mode='after')
    def check(self):
        if self.wo<self.wc or self.wo*self.period/1000>.5:raise ValueError('Observer bandwidth violates sample-time bound')
        if 0<self.b0<.0001:raise ValueError('b0 is zero or at least .0001')
        return self

def at(profile:dict,t:float)->list[float]:
    pts=profile['points']
    if t<=pts[0][0]:return pts[0]
    for a,b in zip(pts,pts[1:]):
        if t<=b[0]:
            f=(t-a[0])/(b[0]-a[0]);return [t]+[a[i]+f*(b[i]-a[i]) for i in range(1,4)]
    return pts[-1]
